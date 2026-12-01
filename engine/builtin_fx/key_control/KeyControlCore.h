// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../../third_party/signalsmith/signalsmith-stretch.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace armix::builtin_fx::key_control {
// Candidate live insert, not the decoder-worker Player processor.
// CONTROL: prepare/release/destruction. AUDIO: setKey/process exclusively.
// One linked stereo spectral engine; fixed 1:1 sample count and latency.
// No FFT cold start on neutral/bypass, no changes to published topology.
template<int WindowMs=80,int HopMs=20>
class BasicCore final {
public:
    static constexpr bool validKey(int key) noexcept {return key>=-6&&key<=6;}
    static bool validFormat(double rate,int maxFrames) noexcept {
        return std::isfinite(rate)&&rate>=44100.&&rate<=96000.&&maxFrames>=16&&maxFrames<=8192;
    }
    bool prepare(double rate,int maxFrames,int initialKey=0) {
        ready_=false;
        if(!validFormat(rate,maxFrames)||!validKey(initialKey))return false;
        rate_=rate;maxFrames_=maxFrames;
        // Candidate balanced fixed profile: 80 ms window, 20 ms hop.
        // No user-facing quality control; measure before qualifying.
        static_assert(WindowMs>=80&&WindowMs<=120&&HopMs>0&&HopMs<=WindowMs/2);
        stretch_.configure(2,int(rate*WindowMs/1000.),int(rate*HopMs/1000.),true);
        stretch_.reset();
        latency_=stretch_.inputLatency()+stretch_.outputLatency();
        hop_=stretch_.intervalSamples();
        if(latency_<=0||hop_<=0||latency_>int(rate*.15))return false;
        for(int c=0;c<2;++c){
            input_[c].assign(maxFrames,0.f);
            wet_[c].assign(maxFrames,0.f);
            delay_[c].assign(latency_,0.f);
        }
        hopRemaining_=0;write_=0;faulted_=false;started_=false;neutralHold_=0;
        fadeStep_=1.f/std::max(1,int(rate*.012));
        keyAlpha_=1.f-std::exp(-float(hop_)/(float(rate)*.035f));
        target_=initialKey;current_=float(initialKey);mapped_=current_;
        wetMix_=initialKey==0?0.f:1.f;
        // Same high-frequency tonality policy as Player, plus fixed automatic
        // formant compensation. Perceptual acceptance is a separate gate.
        stretch_.setTransposeSemitones(mapped_,8000.f/float(rate_));
        stretch_.setFormantFactor(1.f,true);
        ready_=true;
        return true;
    }
    bool ready() const noexcept {return ready_;}
    int latency() const noexcept {return ready_?latency_:0;}
    bool faulted() const noexcept {return faulted_;}
    int targetKey() const noexcept {return target_;}
    bool setKey(int k) noexcept {
        if(!ready_||!validKey(k))return false;
        target_=k;return true;
    }
    bool setInitialKey(int k) noexcept {
        if(started_||!setKey(k))return false;
        current_=mapped_=float(k);wetMix_=k==0?0.f:1.f;
        stretch_.setTransposeSemitones(mapped_,8000.f/float(rate_));
        return true;
    }
    void release() noexcept {ready_=false;}
    // In-place, no alias between L/R. Split oversized callback requests
    // into bounded prepared spans; never resize user/FFT buffers here.
    bool process(float* left,float* right,int frames) noexcept {
        if(!ready_||!left||!right||left==right||frames<0)return false;
        if(frames==0)return true;
        started_=true;
        for(int offset=0;offset<frames;){
            const int n=std::min(maxFrames_,frames-offset);
            float* output[2]={left+offset,right+offset};
            for(int c=0;c<2;++c)
                for(int i=0;i<n;++i){
                    const float v=output[c][i];
                    // Corrupt upstream PCM is local to this insert.
                    input_[c][i]=std::isfinite(v)?v:0.f;
                }
            // Split at the spectral hop boundary: hold a single frequency
            // map throughout its distributed FFT steps. Opt out of the
            // upstream silence shortcut so this clock never pauses.
            if(!faulted_){
                try {
                    for(int at=0;at<n;){
                        if(hopRemaining_==0){
                            current_+=(float(target_)-current_)*keyAlpha_;
                            if(std::abs(float(target_)-current_)<.01f)current_=float(target_);
                            if(current_!=mapped_){
                                mapped_=current_;
                                stretch_.setTransposeSemitones(mapped_,8000.f/float(rate_));
                            }
                            hopRemaining_=hop_;
                        }
                        const int count=std::min(hopRemaining_,n-at);
                        const float* in[2]={input_[0].data()+at,input_[1].data()+at};
                        float* out[2]={wet_[0].data()+at,wet_[1].data()+at};
                        stretch_.process(in,count,out,count,false);
                        hopRemaining_-=count;at+=count;
                    }
                    for(int c=0;c<2&&!faulted_;++c)
                        for(int i=0;i<n;++i)
                            if(!std::isfinite(wet_[c][i])){faulted_=true;break;}
                } catch(...) {faulted_=true;}
            }
            // Fixed latency dry path, even at key 0. Keep the wet engine
            // warm rather than running unbounded history priming on audio.
            // On return to neutral, retain wet output until the last
            // shifted analysis has left the pipeline, then fade to dry.
            // Never abruptly reveal a different timeline at a key change.
            if(target_!=0||current_!=0.f)neutralHold_=latency_+hop_;
            for(int i=0;i<n;++i){
                const float desired=(!faulted_&&(target_!=0||current_!=0.f||neutralHold_>0))?1.f:0.f;
                if(neutralHold_>0&&target_==0&&current_==0.f)--neutralHold_;
                wetMix_+=std::clamp(desired-wetMix_,-fadeStep_,fadeStep_);
                for(int c=0;c<2;++c){
                    const float dry=delay_[c][write_];
                    delay_[c][write_]=input_[c][i];
                    // Never combine invalid wet output, even at zero gain.
                    output[c][i]=(faulted_||wetMix_==0.f)?dry:
                        wetMix_==1.f?wet_[c][i]:dry+(wet_[c][i]-dry)*wetMix_;
                }
                if(++write_==latency_)write_=0;
            }
            offset+=n;
        }
        return !faulted_; // latched local fallback; recreate off RT to recover
    }
private:
    signalsmith::stretch::SignalsmithStretch<float> stretch_{23};
    std::array<std::vector<float>,2> input_,wet_,delay_;
    double rate_=0;
    int maxFrames_=0,latency_=0,hop_=0,hopRemaining_=0,write_=0,target_=0,neutralHold_=0;
    float current_=0.f,mapped_=0.f,wetMix_=0.f,fadeStep_=0.f,keyAlpha_=0.f;
    bool ready_=false,faulted_=false,started_=false;
};
// One shipping candidate profile, longer window only in sonic QA.
using Core=BasicCore<>;
} // namespace armix::builtin_fx::key_control
