// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../HarmonyMusicKey.h"

namespace arsonmix::harmony_v2 {
struct HarmonyMusicGuideFrame final {
    armix::harmony::MusicKeyEstimate key{};
    armix::harmony::MusicChordEstimate chord{};
};

// Single audio thread, fixed-size. Age is expressed in actual rendered samples.
class HarmonyMusicGuide final {
public:
    void prepare(double sampleRate) noexcept {
        const double rate=std::isfinite(sampleRate)?std::clamp(sampleRate,8000.,384000.):48000.;
        chordTimeout_=int(rate*.275+.5);keyTimeout_=int(rate*1.5+.5);
        source_=0;forget();
    }
    void select(std::uint64_t source) noexcept {
        if(source!=source_){source_=source;forget();}
    }
    bool fresh(std::uint64_t source) const noexcept {
        return source!=0&&source==source_&&sourceAge_<chordTimeout_;
    }
    void observe(std::uint64_t source,armix::harmony::MusicKeyEstimate key,
                 armix::harmony::MusicChordEstimate chord) noexcept {
        if(!source||source!=source_)return;
        sourceAge_=0;
        frame_.key=key.valid()&&std::isfinite(key.confidence)?key:armix::harmony::MusicKeyEstimate{};
        frame_.chord=chord.valid()&&std::isfinite(chord.confidence)?chord:armix::harmony::MusicChordEstimate{};
        keyAge_=0;chordAge_=0;
    }
    void advance(int samples) noexcept {
        if(samples<=0)return;
        sourceAge_+=std::min(samples,chordTimeout_-sourceAge_);
        chordAge_+=std::min(samples,chordTimeout_-chordAge_);
        keyAge_+=std::min(samples,keyTimeout_-keyAge_);
    }
    HarmonyMusicGuideFrame read() const noexcept {
        return {keyAge_<keyTimeout_?frame_.key:armix::harmony::MusicKeyEstimate{},
            chordAge_<chordTimeout_?frame_.chord:armix::harmony::MusicChordEstimate{}};
    }
private:
    void forget() noexcept {frame_={};sourceAge_=chordAge_=chordTimeout_;keyAge_=keyTimeout_;}
    HarmonyMusicGuideFrame frame_{};
    std::uint64_t source_=0;
    int chordTimeout_=0,keyTimeout_=0,sourceAge_=0,chordAge_=0,keyAge_=0;
};
} // namespace arsonmix::harmony_v2
