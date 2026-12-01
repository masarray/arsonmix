// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../../third_party/signalsmith/signalsmith-stretch.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <vector>

namespace armix::builtin_fx::key_control {
// Alternate precision engine candidate, NOT registered. Bandlimited variable
// SRC determines the pitch; a frequency-neutral stretch restores duration.
// Source timestamps, rather than callback counts, define the wet timeline.
// All buffers/tables are allocated during prepare; single AUDIO owner.
class PrecisionStreamCandidate final {
    using Index=std::int64_t;
    static constexpr int Q=32, Radius=32, Taps=2*Radius, Phases=128, Cutoffs=16;
    static constexpr double Pi=std::numbers::pi, MaxRatio=1.4142135623730950488;
    static constexpr int SourceSize=128;
public:
    static constexpr bool validKey(int k)noexcept{return k>=-6&&k<=6;}
    static bool validFormat(double rate,int frames)noexcept{return std::isfinite(rate)&&rate>=44100.&&rate<=96000.&&frames>=16&&frames<=8192;}
    bool prepare(double rate,int maxFrames,int initialKey=0){
        ready_=false;
        if(!validFormat(rate,maxFrames)||!validKey(initialKey))return false;
        rate_=rate;
        stretch_.presetDefault(2,float(rate),true);
        stretch_.reset();
        stretch_.setTransposeFactor(1.f);
        inputLatency_=stretch_.inputLatency();
        outputLatency_=stretch_.outputLatency();
        hop_=stretch_.intervalSamples();
        // Enough future source history for the largest permitted ratio,
        // spectral analysis lookahead and the causal FIR's right half.
        baseDelay_=int(std::ceil(outputLatency_+MaxRatio*inputLatency_+Radius+Q+16));
        delay_=baseDelay_+Q;
        if(inputLatency_<=0||hop_<=0||delay_>int(rate*.22))return false;
        std::size_t cap=1;
        while(cap<std::size_t(rate*.60+512))cap*=2;
        mask_=cap-1;
        for(int c=0;c<2;++c){
            virtual_[c].assign(cap,0.f);dry_[c].assign(delay_,0.f);
            source_[c].fill(0.f);wet_[c].fill(0.f);
        }
        timestamps_.assign(cap,0.);
        ratios_.assign(cap,1.f);
        coeff_.resize(Cutoffs*(Phases+1)*Taps);
        buildCoefficients();
        targetKey_=initialKey;ratio_=targetRatio_=keyRatio(initialKey);
        stretch_.setFormantFactor(float(1./ratio_),false);
        ratioAlpha_=1-std::exp(-1./(rate*.025));
        fadeStep_=1.f/std::max(1,int(rate*.012));
        wetMix_=initialKey==0?0.f:1.f;
        clock_=0;write_=0;center_=0;read_=inputLatency_;
        nextSource_=-double(baseDelay_)+outputLatency_;
        qpos_=dryPos_=hopRemaining_=hold_=0;
        faulted_=false;
        // Initial negative-time source is exact silence, never user PCM.
        if(!generate(-1)||write_<read_)return false;
        ready_=true;return true;
    }
    bool ready()const noexcept{return ready_;}
    int latency()const noexcept{return ready_?delay_:0;}
    bool faulted()const noexcept{return faulted_;}
    int targetKey()const noexcept{return targetKey_;}
    // CONTROL-only state restoration after prepare, before publication.
    // No user PCM has arrived: rebuild only the negative-time virtual history.
    bool setInitialKey(int k)noexcept{
        if(!ready_||clock_!=0||!validKey(k)||faulted_)return false;
        targetKey_=k;ratio_=targetRatio_=keyRatio(k);
        stretch_.setFormantFactor(float(1./ratio_),false);
        center_=write_=0;read_=inputLatency_;
        nextSource_=-double(baseDelay_)+outputLatency_;
        wetMix_=k==0?0.f:1.f;hold_=0;
        if(!generate(-1)||write_<read_){faulted_=true;ready_=false;return false;}
        return true;
    }
    bool setKey(int k)noexcept{
        if(!ready_||!validKey(k)||faulted_)return false;
        if(targetKey_!=k){targetKey_=k;targetRatio_=keyRatio(k);}
        return true;
    }
    void release()noexcept{ready_=false;}
    bool process(float* left,float* right,int frames)noexcept{
        if(!ready_||!left||!right||left==right||frames<0)return false;
        for(int i=0;i<frames;++i){
            const float l=std::isfinite(left[i])?left[i]:0.f;
            const float r=std::isfinite(right[i])?right[i]:0.f;
            source_[0][std::size_t(clock_)&(SourceSize-1)]=l;
            source_[1][std::size_t(clock_)&(SourceSize-1)]=r;
            if(!faulted_&&!generate(clock_))faulted_=true;
            if(targetKey_!=0)hold_=delay_+int(rate_*.40);
            else if(hold_>0)--hold_;
            const float desired=!faulted_&&(targetKey_!=0||hold_>0)?1.f:0.f;
            wetMix_+=std::clamp(desired-wetMix_,-fadeStep_,fadeStep_);
            const float dl=dry_[0][dryPos_],dr=dry_[1][dryPos_];
            dry_[0][dryPos_]=l;dry_[1][dryPos_]=r;
            left[i]=faulted_||wetMix_==0.f?dl:wetMix_==1.f?wet_[0][qpos_]:dl+(wet_[0][qpos_]-dl)*wetMix_;
            right[i]=faulted_||wetMix_==0.f?dr:wetMix_==1.f?wet_[1][qpos_]:dr+(wet_[1][qpos_]-dr)*wetMix_;
            if(++dryPos_==delay_)dryPos_=0;
            ++clock_;
            if(++qpos_==Q){
                qpos_=0;
                if(!faulted_){
                    try{if(!renderQuantum(clock_-Q))faulted_=true;}
                    catch(...){faulted_=true;}
                }
            }
        }
        return !faulted_;
    }
private:
    static double keyRatio(int k)noexcept{return std::pow(2.,k/12.);}
    std::size_t ring(Index i)const noexcept{return std::size_t(i)&mask_;}
    const float* table(int cut,int phase)const noexcept{
        return coeff_.data()+(cut*(Phases+1)+phase)*Taps;
    }
    void buildCoefficients(){
        for(int c=0;c<Cutoffs;++c){
            const double cutoff=.94*(1.-(1.-1./MaxRatio)*c/(Cutoffs-1));
            for(int p=0;p<=Phases;++p){
                const double frac=double(p)/Phases;
                float* dst=coeff_.data()+(c*(Phases+1)+p)*Taps;
                double norm=0;
                for(int j=0;j<Taps;++j){
                    const double d=j-Radius+1-frac;
                    const double w=std::abs(d)>=Radius?0.:
                        (std::abs(d)<1e-12?cutoff:std::sin(Pi*cutoff*d)/(Pi*d))*
                        (.42+.5*std::cos(Pi*d/Radius)+.08*std::cos(2*Pi*d/Radius));
                    dst[j]=float(w);norm+=w;
                }
                for(int j=0;j<Taps;++j)dst[j]/=float(norm);
            }
        }
    }
    bool generate(Index latest)noexcept{
        // At most two new samples per input frame in the supported range;
        // preparation additionally fills the finite negative-time preroll.
        while(Index(std::floor(nextSource_))+Radius<=latest){
            if(write_-center_>=Index(mask_))return false;
            const Index base=Index(std::floor(nextSource_));
            const auto slot=ring(write_);
            timestamps_[slot]=nextSource_;ratios_[slot]=float(ratio_);
            float l=0,r=0;
            if(base+Radius>=0){
                const double ph=(nextSource_-double(base))*Phases;
                const int p=std::clamp(int(ph),0,Phases-1);
                const float pf=float(ph-p);
                const double cf=(1.-1./std::max(1.,ratio_))/(1.-1./MaxRatio)*(Cutoffs-1);
                const int c=std::clamp(int(cf),0,Cutoffs-2);
                const float cw=float(std::clamp(cf-c,0.,1.));
                const float *a=table(c,p),*b=table(c,p+1),*d=table(c+1,p),*e=table(c+1,p+1);
                for(int j=0;j<Taps;++j){
                    const Index src=base-Radius+1+j;
                    if(src<0)continue;
                    if(src>latest||latest-src>=SourceSize)return false;
                    const float x=a[j]+(b[j]-a[j])*pf;
                    const float y=d[j]+(e[j]-d[j])*pf;
                    const float weight=x+(y-x)*cw;
                    const auto at=std::size_t(src)&(SourceSize-1);
                    l+=weight*source_[0][at];r+=weight*source_[1][at];
                }
            }
            virtual_[0][slot]=l;virtual_[1][slot]=r;
            ++write_;
            // Update ratio according to elapsed SOURCE time, not callbacks.
            const double step=ratio_;
            nextSource_+=step;
            ratio_+=(targetRatio_-ratio_)*std::min(1.,ratioAlpha_*step);
            if(std::abs(targetRatio_-ratio_)<1e-8)ratio_=targetRatio_;
        }
        return true;
    }
    bool renderQuantum(Index outputStart){
        for(int at=0;at<Q;){
            if(center_>=write_)return false;
            if(hopRemaining_==0){
                // The formant correction follows the actual analysis
                // timestamp and is held throughout each distributed hop.
                stretch_.setFormantFactor(1.f/ratios_[ring(center_)],false);
                hopRemaining_=hop_;
            }
            const int count=std::min(Q-at,hopRemaining_);
            const double targetCenter=double(outputStart+at+count-baseDelay_+outputLatency_);
            while(center_<write_&&timestamps_[ring(center_)]<targetCenter)++center_;
            if(center_>=write_)return false;
            const Index end=center_+inputLatency_;
            if(end<read_||end>write_||end-read_>Index(input_[0].size()))return false;
            const int n=int(end-read_);
            for(int c=0;c<2;++c)
                for(int i=0;i<n;++i)input_[c][i]=virtual_[c][ring(read_+i)];
            const float* in[]={input_[0].data(),input_[1].data()};
            float* out[]={wet_[0].data()+at,wet_[1].data()+at};
            stretch_.process(in,n,out,count,false);
            for(int c=0;c<2;++c)for(int i=0;i<count;++i)
                if(!std::isfinite(out[c][i]))return false;
            read_=end;hopRemaining_-=count;at+=count;
        }
        return true;
    }
    signalsmith::stretch::SignalsmithStretch<float> stretch_{23};
    std::array<std::array<float,SourceSize>,2> source_{};
    std::array<std::array<float,Q>,2> wet_{};
    std::array<std::array<float,Q*2+8>,2> input_{};
    std::array<std::vector<float>,2> virtual_,dry_;
    std::vector<double> timestamps_;
    std::vector<float> ratios_,coeff_;
    std::size_t mask_=0;
    Index clock_=0,write_=0,center_=0,read_=0;
    double rate_=0,nextSource_=0,ratio_=1,targetRatio_=1,ratioAlpha_=0;
    int inputLatency_=0,outputLatency_=0,hop_=0,baseDelay_=0,delay_=0;
    int qpos_=0,dryPos_=0,hopRemaining_=0,hold_=0,targetKey_=0;
    float wetMix_=0,fadeStep_=0;
    bool ready_=false,faulted_=false;
};
} // namespace armix::builtin_fx::key_control
