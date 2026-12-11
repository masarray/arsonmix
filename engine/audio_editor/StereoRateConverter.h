// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EditorProject.h"
#include <array>
#include <numbers>

namespace armix::editor {
// Worker-only streaming band-limited stereo SRC. Rational frame mapping
// preserves duration, a 256-phase Blackman-windowed sinc bank is prepared
// once per job. Downsampling widens the filter in source frames. No full
// file allocation, no RT resampling, no repeated input seek per sample.
class StereoRateConverter final {
public:
    static constexpr unsigned phases=256, quantum=256;
    StereoRateConverter(unsigned source,unsigned target):source_(source),target_(target){
        if(!validRate(source)||!validRate(target)||source==target)return;
        const double cutoff=.94*std::min(1.0,double(target)/source);
        radius_=static_cast<int>(std::ceil(16/cutoff));
        taps_=2*radius_;
        bank_.resize(phases*static_cast<std::size_t>(taps_));
        for(unsigned phase=0;phase<phases;++phase){
            double sum=0;auto* k=bank_.data()+phase*taps_;
            const double fraction=double(phase)/phases;
            for(int t=0;t<taps_;++t){
                const double x=t-radius_+1-fraction;
                const double z=std::numbers::pi*x*cutoff;
                const double w=std::abs(x)>=radius_?0:
                    .42+.5*std::cos(std::numbers::pi*x/radius_)+.08*std::cos(2*std::numbers::pi*x/radius_);
                k[t]=float(w*cutoff*(std::abs(z)<1e-12?1:std::sin(z)/z));sum+=k[t];
            }
            for(int t=0;t<taps_;++t)k[t]=float(k[t]/sum);
        }
        const auto capacity=static_cast<std::size_t>((std::uint64_t(quantum)*source+target-1)/target)+taps_+4;
        inL_.resize(capacity);inR_.resize(capacity);
    }
    static bool validRate(unsigned rate)noexcept{return rate>=8000&&rate<=384000;}
    Frame outputLength(Frame frames)const noexcept{
        if(frames<=0||frames>maxFrame||!validRate(source_)||!validRate(target_))return 0;
        // Split quotient/remainder rather than overflow multiplying frames.
        const auto q=frames/source_,r=frames%source_;
        if(q>maxFrame/target_)return 0;
        const auto n=q*target_+(r*target_+source_-1)/source_;
        return n<=maxFrame?n:0;
    }
    // Reader: source-rate frames. Output: target-rate frames. The final
    // partial sample uses edge extension, not injected silence.
    template<class Reader>
    bool read(Frame sourceFrames,Frame at,int count,float* l,float* r,Reader&& reader){
        const auto total=outputLength(sourceFrames);
        if(!l||!r||l==r||at<0||count<=0||at>total||count>total-at)return false;
        if(source_==target_)return reader(at,count,l,r);
        if(bank_.empty())return false;
        for(int pos=0;pos<count;){
            const int n=std::min<int>(quantum,count-pos);
            const auto first=position(at+pos),last=position(at+pos+n-1);
            const Frame lo=std::max<Frame>(0,first.first-radius_+1);
            const Frame hi=std::min<Frame>(sourceFrames,last.first+radius_+1);
            if(hi<=lo||hi-lo>static_cast<Frame>(inL_.size())||
               !reader(lo,static_cast<int>(hi-lo),inL_.data(),inR_.data()))return false;
            for(int i=0;i<n;++i){
                const auto [center,phase]=position(at+pos+i);
                const auto* k=bank_.data()+phase*taps_;
                double a=0,b=0;
                for(int t=0;t<taps_;++t){
                    const auto frame=std::clamp<Frame>(center-radius_+1+t,0,sourceFrames-1)-lo;
                    a+=double(inL_[static_cast<std::size_t>(frame)])*k[t];
                    b+=double(inR_[static_cast<std::size_t>(frame)])*k[t];
                }
                l[pos+i]=static_cast<float>(a);r[pos+i]=static_cast<float>(b);
            }
            pos+=n;
        }
        return true;
    }
private:
    std::pair<Frame,unsigned> position(Frame out)const noexcept{
        const auto rem=(out%target_)*source_;
        const auto center=(out/target_)*source_+rem/target_;
        return {center,static_cast<unsigned>((rem%target_)*phases/target_)};
    }
    unsigned source_,target_;int radius_{},taps_{};
    std::vector<float> bank_,inL_,inR_;
};
} // namespace armix::editor
