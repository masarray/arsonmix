// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ParameterPort.h"
#include "../../engine/builtin_fx/HarmonyMusicKey.h"

namespace rappson {
// Preserve all scale tones (including passing notes). A confident borrowed
// chord may admit its own notes; it never replaces the scale with a triad.
inline unsigned musicCorrectionMask(armix::harmony::MusicKeyEstimate key,
                                    armix::harmony::MusicChordEstimate chord) noexcept {
    if(!key.valid())return 0;
    auto mask=scaleMask(unsigned(key.key),unsigned(key.scale));
    if(chord.valid()&&std::isfinite(chord.confidence)&&chord.confidence>=.10f){
        const unsigned root=static_cast<unsigned>(chord.root);
        const auto add=[&](unsigned offset){mask|=1u<<((root+offset)%12u);};
        add(0);add(chord.quality==0?4:3);add(7);
        if(chord.seventh==10||chord.seventh==11)add(static_cast<unsigned>(chord.seventh));
    }
    return mask;
}
// A tonal center is often ambiguous during quick changes even when the
// pitch-class set is clear. Accumulate admitted triad evidence (not the singer)
// on a longer horizon. The result is a relative-major mask, NOT a claimed
// tonic; this fallback is used only by AntiVals when the key is uncertain.
// One lightweight accumulator per source; no second PCM analyzer.
class ChordScaleEvidence final {
public:
    void prepare(double rate) noexcept { window_=std::max(1u,static_cast<unsigned>(rate*.1+.5));reset(); }
    void reset() noexcept {
        history_={}; sum_={}; bucket_={}; span_=validSpan_=validBins_=head_=0;
        tonal_={}; pending_=-1; dwell_=uncertain_=0; accepted_={};
    }
    void observe(armix::harmony::MusicChordEstimate chord,unsigned frames) noexcept {
        const bool valid=chord.valid()&&std::isfinite(chord.confidence)&&chord.confidence>=.10f;
        while(frames){
            const unsigned n=std::min(frames,window_-span_);
            if(valid){
                const unsigned root=unsigned(chord.root);
                for(unsigned offset:{0u,chord.quality==0?4u:3u,7u})
                    bucket_[(root+offset)%12]+=n;
                validSpan_+=n;
            }
            span_+=n;frames-=n;
            if(span_==window_){finish();span_=validSpan_=0;bucket_={};}
        }
    }
    armix::harmony::MusicKeyEstimate estimate()const noexcept{return accepted_;}
private:
    void finish() noexcept {
        const bool tonal=validSpan_>=window_/2;
        if(tonal_[head_])--validBins_;
        for(unsigned pc=0;pc<12;++pc){
            sum_[pc]-=history_[head_][pc];
            history_[head_][pc]=tonal?bucket_[pc]:0;
            sum_[pc]+=history_[head_][pc];
        }
        tonal_[head_]=tonal;if(tonal)++validBins_;head_=(head_+1)%history_.size();
        unsigned mass=0,classes=0;for(auto x:sum_)mass+=x;
        if(mass)for(auto x:sum_)if(double(x)/mass>=.04)++classes;
        unsigned best=0,second=0;int root=-1;
        if(tonal&&validBins_>=12&&classes>=6)for(unsigned k=0;k<12;++k){
            unsigned score=0;const auto mask=scaleMask(k,0);
            for(unsigned pc=0;pc<12;++pc)if(mask&(1u<<pc))score+=sum_[pc];
            if(score>best){second=best;best=score;root=int(k);}
            else second=std::max(second,score);
        }
        if(root<0||!mass||double(best)/mass<.88||double(best-second)/mass<.035){
            pending_=-1;dwell_=0;if(++uncertain_>=10){accepted_={};uncertain_=10;}return;
        }
        if(root!=pending_){pending_=root;dwell_=1;}else dwell_=std::min(3u,dwell_+1);
        // Eligibility margin, not a calibrated tonic probability.
        if(dwell_>=3){accepted_={root,0,.045f};uncertain_=0;}
        else if(++uncertain_>=10){accepted_={};uncertain_=10;}
    }
    std::array<std::array<unsigned,12>,48> history_{};
    std::array<unsigned,12> sum_{},bucket_{};
    std::array<bool,48> tonal_{};
    armix::harmony::MusicKeyEstimate accepted_{};
    unsigned window_=1,span_=0,validSpan_=0,validBins_=0,head_=0,dwell_=0,uncertain_=0;
    int pending_=-1;
};

// Sample-aged acceptance for native AntiVals. Same thresholds as RappSon;
// no new detector, buffers or allocation. The subscriber owns this state.
class MusicGuideLatch final {
public:
    void prepare(double rate) noexcept {
        keyTimeout_=static_cast<unsigned>(rate*.65);
        chordTimeout_=static_cast<unsigned>(rate*.10);
        reset();
    }
    void reset() noexcept {
        key_={}; chord_={}; keyAge_=keyTimeout_; chordAge_=chordTimeout_;
    }
    void observe(armix::harmony::MusicKeyEstimate key,
                 armix::harmony::MusicChordEstimate chord) noexcept {
        if(key.valid()&&std::isfinite(key.confidence)&&key.confidence>=.045f){
            if(!key_.valid()||scaleMask(unsigned(key_.key),unsigned(key_.scale))!=
                scaleMask(unsigned(key.key),unsigned(key.scale))){
                chord_={};chordAge_=chordTimeout_;
            }
            key_=key;keyAge_=0;
        }
        if(chord.valid()&&std::isfinite(chord.confidence)&&chord.confidence>=.10f){
            chord_=chord;chordAge_=0;
        }
    }
    void advance(unsigned frames) noexcept {
        keyAge_+=std::min(frames,keyTimeout_-keyAge_);
        chordAge_+=std::min(frames,chordTimeout_-chordAge_);
    }
    unsigned mask() const noexcept {
        return keyAge_<keyTimeout_?
            musicCorrectionMask(key_,chordAge_<chordTimeout_?chord_:armix::harmony::MusicChordEstimate{}):0;
    }
private:
    armix::harmony::MusicKeyEstimate key_{};
    armix::harmony::MusicChordEstimate chord_{};
    unsigned keyAge_=0,keyTimeout_=1,chordAge_=0,chordTimeout_=1;
};
} // namespace rappson
