// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rappson::dsp {
// Decimated YIN difference + cumulative mean normalized difference.
// Immutable analysis frame, bounded work spread across the following hop.
// No zero padding, no allocations, no callback-sized analysis spikes.
class PitchTracker final {
public:
    struct Observation {double at=0.;float hz=0.f,confidence=0.f;};
    enum class Analysis { balanced, live, fastHigh };
    void prepare(double rate,Analysis profile=Analysis::balanced) noexcept {
        rate_=rate;dec_=std::max(1,static_cast<int>(std::lround(rate/8000.)));
        fs_=rate/dec_;
        // The default profile is the qualified v0.4.1 algorithm unchanged.
        // Shorter source windows and analysis hops reduce observation age.
        profile_=profile;window_=profile==Analysis::fastHigh?64:profile==Analysis::live?96:128;
        const double seconds=profile==Analysis::fastHigh?.003:profile==Analysis::live?.004:.006;
        hop_=std::max(16,static_cast<int>(std::lround(fs_*seconds)));
        if(profile==Analysis::balanced)hop_=std::max(24,hop_);
        alpha_=static_cast<float>(1.-std::exp(-2.*3.141592653589793*2400./rate));
        reset();
    }
    void reset() noexcept {
        ring_={};frame_={};difference_={};observations_={};
        low1_=low2_=0;cursor_=filled_=decCount_=hopCount_=lag_=0;
        maxLag_=minLag_=0;count_=next_=0;running_=false;center_=0.;revision_=0;
    }
    void push(float x,std::uint64_t time,unsigned inputType) noexcept {
        low1_+=alpha_*(x-low1_);low2_+=alpha_*(low1_-low2_);
        if(++decCount_<dec_)return;
        decCount_=0;
        ring_[cursor_]=low2_;cursor_=(cursor_+1)&511;filled_=std::min(512,filled_+1);
        if(running_){
            // Each hop has at most ceil(maxLag/hop) difference evaluations per tick.
            const int work=(maxLag_+hop_-1)/hop_;
            for(int n=0;n<work&&lag_<=maxLag_;++n,++lag_){
                float d=0;
                for(int j=0;j<window_;++j){const float v=frame_[j]-frame_[j+lag_];d+=v*v;}
                difference_[lag_]=d;
            }
            if(lag_>maxLag_){finish();running_=false;}
        }
        if(++hopCount_<hop_)return;
        hopCount_=0;
        constexpr std::array<float,5> low{145,90,65,65,55};
        constexpr std::array<float,5> high{1200,900,500,1400,400};
        const auto type=std::min(inputType,4u);
        minLag_=std::max(2,static_cast<int>(fs_/high[type]));
        const float floor=profile_==Analysis::fastHigh?std::max(160.f,low[type]):low[type];
        maxLag_=std::min(180,static_cast<int>(std::ceil(fs_/floor)));
        const int length=window_+maxLag_;
        if(filled_<length)return;
        float energy=0,mean=0;
        for(int j=0;j<length;++j){frame_[j]=ring_[(cursor_+512-length+j)&511];mean+=frame_[j];}
        mean/=static_cast<float>(length);
        for(int j=0;j<length;++j){frame_[j]-=mean;energy+=frame_[j]*frame_[j];}
        center_=static_cast<double>(time)-.5*(length-1)*dec_;
        if(energy/static_cast<float>(length)<2.e-8f){publish({center_,0,0});return;}
        lag_=1;running_=true;
    }
    Observation at(double sourceTime) const noexcept {
        Observation best{};double distance=fs_>0?rate_*(profile_==Analysis::fastHigh?.0045:profile_==Analysis::live?.006:.009):0.;
        for(unsigned i=0;i<count_;++i){
            const auto& v=observations_[i];const auto d=std::abs(v.at-sourceTime);
            if(d<distance){distance=d;best=v;}
        }
        return best;
    }
    unsigned revision() const noexcept {return revision_;}
    Observation latest() const noexcept {return count_?observations_[(next_+15)&15]:Observation{};}
private:
    Analysis profile_=Analysis::balanced;
    int window_=128;
    void publish(Observation o) noexcept {
        observations_[next_]=o;next_=(next_+1)&15;count_=std::min(count_+1,16u);++revision_;
    }
    void finish() noexcept {
        float sum=0;difference_[0]=1.f;
        for(int i=1;i<=maxLag_;++i){sum+=difference_[i];difference_[i]=sum>1.e-20f?difference_[i]*i/sum:1.f;}
        int best=0;
        for(int i=minLag_;i<maxLag_;++i){
            if(difference_[i]<.16f){
                while(i<maxLag_&&difference_[i+1]<difference_[i])++i;
                best=i;break;
            }
        }
        if(!best){publish({center_,0,0});return;}
        float offset=0;
        if(best>1&&best<maxLag_){
            const float a=difference_[best-1],b=difference_[best],c=difference_[best+1],den=a-2*b+c;
            if(std::abs(den)>1.e-8f)offset=std::clamp(.5f*(a-c)/den,-.5f,.5f);
        }
        const float hz=static_cast<float>(fs_)/(best+offset);
        if(profile_==Analysis::fastHigh&&hz<160.f){publish({center_,0,0});return;}
        publish({center_,hz,std::clamp(1.f-difference_[best],0.f,1.f)});
    }
    double rate_=48000,fs_=8000,center_=0;
    float alpha_=0,low1_=0,low2_=0;
    int dec_=6,hop_=48,cursor_=0,filled_=0,decCount_=0,hopCount_=0,lag_=0,minLag_=0,maxLag_=0;
    unsigned count_=0,next_=0,revision_=0;bool running_=false;
    std::array<float,512> ring_{},frame_{};
    std::array<float,181> difference_{};
    std::array<Observation,16> observations_{};
};
}
