// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace arsonmix::harmony_v2 {
// One normalized correlation per decimated sample. The frozen analysis window
// keeps decisions independent of the host callback's quantum.
class LivePitch {
public:
    void prepare(double sampleRate) noexcept
    {
        decimation_ = std::max(1, static_cast<int>(sampleRate / 6000.));
        rate_ = float(sampleRate / decimation_);
        minLag_ = std::max(2, static_cast<int>(rate_ / 900.f)-1);
        maxLag_ = std::min(112, static_cast<int>(std::ceil(rate_ / 65.f))+1);
        ring_.fill(0.f);
        frame_.fill(0.f);
        scores_.fill(0.f);
        position_ = seen_ = counter_ = 0;
        lag_ = maxLag_ + 1;
        average_ = hz_ = pending_ = 0.f;
        missed_ = cooldown_ = 0;
        confidence_=0.f;sequence_=0;ambiguous_=0;
    }

    float hz() const noexcept { return hz_; }
    float confidence() const noexcept {return confidence_;}
    unsigned sequence() const noexcept {return sequence_;}
    void setExpressive(bool enabled) noexcept {if(expressive_!=enabled){expressive_=enabled;pending_=0;ambiguous_=0;}}

    void push(float mono) noexcept
    {
        average_ += mono;
        if (++counter_ != decimation_)
            return;
        ring_[position_++ & 255u] = average_ / decimation_;
        counter_ = 0;
        average_ = 0.f;
        if (seen_ < 256 && ++seen_ < 256)
            return;
        if (cooldown_ > 0) { --cooldown_; return; }
        if (lag_ > maxLag_) {
            float mean = 0.f;
            for (unsigned i = 0; i < frame_.size(); ++i) {
                frame_[i] = ring_[(position_ + i) & 255u];
                mean += frame_[i];
            }
            mean /= float(frame_.size());
            float energy = 0.f;
            for (auto& value : frame_) {
                value -= mean;
                energy += value * value;
            }
            if (energy < .00025f) {
                hz_ = pending_ = confidence_ = 0.f;
                ambiguous_=0;++sequence_;
                cooldown_ = 47;
                return;
            }
            lag_ = minLag_;
        }
        float ab = 0.f, aa = 0.f, bb = 0.f;
        for (int i = 128; i < 256; i += 2) {
            const float a = frame_[i], b = frame_[i - lag_];
            ab += a * b;
            aa += a * a;
            bb += b * b;
        }
        scores_[lag_] = ab / std::sqrt(aa * bb + 1e-18f);
        if (++lag_ > maxLag_)
            updatePitch();
    }

private:
    void updatePitch() noexcept
    {
        const auto best = *std::max_element(scores_.begin()+minLag_, scores_.begin()+maxLag_+1);
        ++sequence_;
        float candidate=0.f,candidateScore=0.f,continuous=0.f,continuousScore=0.f;
        for (int i = minLag_+1; i < maxLag_; ++i) {
            const float a = scores_[i-1], b = scores_[i], c = scores_[i+1];
            if (b < .69f || b < best*.88f || b < a || b <= c)
                continue;
            const float hz=rate_ / (i + .5f * (a-c)/(a-2.f*b+c));
            if(!expressive_){candidate=hz;candidateScore=b;break;}
            if(!std::isfinite(hz)||hz<65.f||hz>900.f)continue;
            if(candidate==0.f){candidate=hz;candidateScore=b;}
            // No additional correlation sweeps; use competing peaks from
            // the existing bounded search and prefer short-term continuity.
            if(hz_>0.f&&std::abs(hz-hz_)<.12f*hz_&&b>continuousScore){continuous=hz;continuousScore=b;}
        }
        if (candidate < 65.f || candidate > 900.f) {
            confidence_=0.f;ambiguous_=0;
            if (++missed_ >= (expressive_?2:3)) hz_ = 0.f;
            pending_ = 0.f;
            return;
        }
        if(expressive_&&continuous>0.f&&candidate>1.75f*continuous&&candidate<2.25f*continuous&&continuousScore>=candidateScore-.035f){
            // At most two extra ambiguous frames; real octave leaps are not locked out.
            if(ambiguous_<3)++ambiguous_;
            if(ambiguous_<=2){candidate=continuous;candidateScore=continuousScore;}
        }else ambiguous_=0;
        confidence_=std::clamp(candidateScore,0.f,1.f);
        missed_ = 0;
        if (hz_ == 0.f || std::abs(candidate-hz_) < .07f*hz_) {
            hz_ = hz_ == 0.f ? candidate : hz_ + (expressive_?.7f:.4f)*(candidate-hz_);
            pending_ = 0.f;
        } else if (std::abs(candidate-pending_) < .04f*candidate) {
            hz_ = candidate;
            pending_ = 0.f;
        } else {
            pending_ = candidate;
        }
    }

    std::array<float,256> ring_{}, frame_{};
    std::array<float,113> scores_{};
    unsigned position_ = 0, seen_ = 0;
    int counter_ = 0, decimation_ = 1, minLag_ = 0, maxLag_ = 0, lag_ = 0, missed_ = 0, cooldown_ = 0;
    float average_ = 0.f, rate_ = 0.f, hz_ = 0.f, pending_ = 0.f,confidence_=0.f;
    unsigned sequence_=0,ambiguous_=0;
    bool expressive_=false;
};
}
