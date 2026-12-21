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
        conditioningAlpha_=float(-std::expm1(-6.283185307179586*1200./rate_));
        conditioning1_=conditioning2_=0.f;
        minLag_ = std::max(2, static_cast<int>(rate_ / 900.f)-1);
        maxLag_ = std::min(112, static_cast<int>(std::ceil(rate_ / 65.f))+1);
        ring_.fill(0.f);
        frame_.fill(0.f);
        scores_.fill(0.f);
        position_ = seen_ = counter_ = 0;
        lag_ = maxLag_ + 1;
        average_ = hz_ = pending_ = referenceEnergy_ = 0.f;
        missed_ = cooldown_ = 0;
        confidence_=0.f;sequence_=0;ambiguous_=0;
        fastLag_=0;fastPending_=0.f;fastMax_=0;fastWait_=0;fastAttempts_=0;
    }

    float hz() const noexcept { return hz_; }
    float confidence() const noexcept {return confidence_;}
    unsigned sequence() const noexcept {return sequence_;}
    void setExpressive(bool enabled) noexcept {if(expressive_!=enabled){expressive_=enabled;pending_=0;ambiguous_=0;fastLag_=0;fastPending_=0;fastWait_=0;fastAttempts_=0;conditioning1_=conditioning2_=0.f;}}

    void push(float mono) noexcept
    {
        average_ += mono;
        if (++counter_ != decimation_)
            return;
        float x=average_/decimation_;
        // Boxcar decimation alone overweights integer lag alignment of
        // upper harmonics. In live Harmony only, condition the detector
        // bandwidth with two rate-normalized poles at the decimated rate.
        // This is NOT an audio output filter or extra lead PCM delay.
        if(expressive_){conditioning1_+=conditioningAlpha_*(x-conditioning1_);conditioning2_+=conditioningAlpha_*(conditioning1_-conditioning2_);x=conditioning2_;}
        ring_[position_++ & 255u] = x;
        counter_ = 0;
        average_ = 0.f;
        if(seen_<256)++seen_;
        // A short acquisition sweep owns the same decimated ring and
        // frame storage. Two independent high-confidence snapshots must
        // agree before publishing; normal tracking resumes after lock.
        if(expressive_&&hz_==0.f&&seen_>=112&&(lag_>maxLag_||fastLag_>0)&&cooldown_==0){
            if(fastAcquire())return;
        }
        if(seen_<256)return;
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
            // This half-frame is frozen for every lag in the sweep.
            // Keep the original float accumulation order, once per frame.
            referenceEnergy_ = 0.f;
            for (int i = 128; i < 256; i += 2)
                referenceEnergy_ += frame_[i] * frame_[i];
            lag_ = minLag_;
        }
        float ab = 0.f, bb = 0.f;
        for (int i = 128; i < 256; i += 2) {
            const float a = frame_[i], b = frame_[i - lag_];
            ab += a * b;
            bb += b * b;
        }
        scores_[lag_] = ab / std::sqrt(referenceEnergy_ * bb + 1e-18f);
        if (++lag_ > maxLag_)
            updatePitch();
    }

private:
    bool fastAcquire() noexcept {
        if(fastWait_>0){--fastWait_;return true;}
        if(fastLag_==0){
            const int available=int(seen_);
            fastMax_=std::min(maxLag_,(available-4)/2);
            if(fastMax_<=minLag_+2)return false;
            // Freeze the newest valid samples; compare two windows of
            // equal length, at least one period for every tested lag.
            const int n=2*fastMax_+2;
            float mean=0.f;
            for(int i=256-n;i<256;++i){frame_[i]=ring_[(position_+unsigned(i))&255u];mean+=frame_[i];}
            mean/=float(n);
            float energy=0.f;
            for(int i=256-n;i<256;++i){frame_[i]-=mean;energy+=frame_[i]*frame_[i];}
            if(energy<.00025f){fastPending_=0;fastAttempts_=0;fastWait_=std::max(3,int(rate_*.004f));return true;}
            fastLag_=minLag_;
        }
        // At most three 56-product correlations per decimated sample;
        // no callback-sized burst, allocation, extra history or FFT.
        for(int work=0;work<3&&fastLag_<=fastMax_;++work,++fastLag_){
            float ab=0.f,energy=0.f;
            for(int i=256-fastMax_;i<256;i+=2){
                const float a=frame_[i],b=frame_[i-fastLag_];ab+=a*b;energy+=a*a+b*b;
            }
            scores_[fastLag_]=energy>.00025f?2.f*ab/energy:0.f;
        }
        if(fastLag_<=fastMax_)return true;
        const float best=*std::max_element(scores_.begin()+minLag_,scores_.begin()+fastMax_+1);
        float candidate=0.f,score=0.f;
        for(int i=minLag_+1;i<fastMax_;++i){
            const float a=scores_[i-1],b=scores_[i],c=scores_[i+1];
            if(b<.75f||b<a||b<=c)continue;
            const float curvature=a-2.f*b+c;
            const float offset=.5f*(a-c)/curvature;
            // Integer lag can underestimate a short high-harmonic period
            // while its double lands exactly on a sample. Compare the
            // interpolated peak, not integer score, before shortest-period
            // selection. Two separate frames still must agree.
            const float peak=std::min(1.f,b-.25f*(a-c)*offset);
            if(peak<.90f||peak<best*.88f)continue;
            const float hz=rate_/(i+offset);
            if(std::isfinite(hz)&&hz>=65.f&&hz<=900.f){candidate=hz;score=peak;break;}
        }
        fastLag_=0;++fastAttempts_;
        if(candidate>0.f&&fastPending_>0.f&&std::abs(candidate-fastPending_)<.025f*candidate){
            hz_=candidate;confidence_=score;pending_=fastPending_=0;missed_=cooldown_=0;
            ambiguous_=0;fastAttempts_=0;lag_=maxLag_+1;++sequence_;return true;
        }
        fastPending_=candidate;
        // Full-history fallback when short windows cannot establish pitch.
        // On failure permit the normal sweep, instead of indefinite retry.
        if(seen_>=256&&(candidate==0.f||fastAttempts_>=3)){fastWait_=0;fastAttempts_=0;fastPending_=0;return false;}
        fastWait_=std::max(3,int(rate_*.003f));return true;
    }
    float latestPeriodScore(float period,unsigned window) const noexcept {
        const auto lag=static_cast<unsigned>(period);
        const float fraction=period-static_cast<float>(lag);
        float ab=0.f,energy=0.f;
        for(unsigned i=0;i<window;++i){
            const unsigned last=position_-1u-i;
            const float a=ring_[last&255u], b0=ring_[(last-lag)&255u];
            const float b=b0+fraction*(ring_[(last-lag-1u)&255u]-b0);
            ab+=a*b;energy+=a*a+b*b;
        }
        return energy>.00025f?2.f*ab/energy:0.f;
    }

    bool newestConfirmsChange(float& candidate,float score) const noexcept {
        // Only resolve nearby, well-supported note transitions. Octave
        // ambiguity and large leaps still need the existing second frame.
        if(!expressive_||score<.89f||candidate<.75f*hz_||candidate>1.333f*hz_)
            return false;
        const auto window=std::clamp(static_cast<unsigned>(rate_/candidate),16u,40u);
        const float lag=rate_/candidate;
        const float center=std::round(lag);
        const float a=latestPeriodScore(center-1.f,window);
        const float b=latestPeriodScore(center,window);
        const float c=latestPeriodScore(center+1.f,window);
        if(b<a||b<c||a+c>=2.f*b) return false;
        const float correction=.5f*(a-c)/(a-2.f*b+c);
        const float refined=center+correction;
        const float peak=b-.25f*(a-c)*correction;
        if(std::abs(refined-lag)>.035f*lag||peak<.93f||
           peak-latestPeriodScore(rate_/hz_,window)<.23f) return false;
        const float hz=rate_/refined;
        if(hz<65.f||hz>900.f) return false;
        candidate=hz;
        return true;
    }

    void updatePitch() noexcept
    {
        const auto best = *std::max_element(scores_.begin()+minLag_, scores_.begin()+maxLag_+1);
        ++sequence_;
        float candidate=0.f,candidateScore=0.f,continuous=0.f,continuousScore=0.f;
        for (int i = minLag_+1; i < maxLag_; ++i) {
            const float a = scores_[i-1], b = scores_[i], c = scores_[i+1];
            if (b < .69f || b < a || b <= c)continue;
            const float offset=.5f*(a-c)/(a-2.f*b+c);
            const float score=expressive_?std::min(1.f,b-.25f*(a-c)*offset):b;
            if(score<best*.88f)continue;
            const float hz=rate_/(i+offset);
            if(!expressive_){candidate=hz;candidateScore=b;break;}
            if(!std::isfinite(hz)||hz<65.f||hz>900.f)continue;
            if(candidate==0.f){candidate=hz;candidateScore=score;}
            // No additional correlation sweeps; use competing peaks from
            // the existing bounded search and prefer short-term continuity.
            if(hz_>0.f&&std::abs(hz-hz_)<.12f*hz_&&score>continuousScore){continuous=hz;continuousScore=score;}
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
        } else if (std::abs(candidate-pending_) < .04f*candidate || newestConfirmsChange(candidate,candidateScore)) {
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
    int fastLag_=0,fastMax_=0,fastWait_=0,fastAttempts_=0;
    float fastPending_=0.f;
    float conditioningAlpha_=1.f,conditioning1_=0.f,conditioning2_=0.f;
    float referenceEnergy_=0.f;
    bool expressive_=false;
};
}
