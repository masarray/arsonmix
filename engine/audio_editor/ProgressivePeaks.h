// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EditorProject.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <vector>

namespace armix::editor {
struct StereoPeak {
    float minL{},maxL{},minR{},maxR{};
    bool present{};
    void add(float l,float r)noexcept{
        if(!std::isfinite(l)||!std::isfinite(r))return;
        if(!present){minL=maxL=l;minR=maxR=r;present=true;return;}
        minL=std::min(minL,l);maxL=std::max(maxL,l);
        minR=std::min(minR,r);maxR=std::max(maxR,r);
    }
    void merge(const StereoPeak& p)noexcept{
        if(p.present){add(p.minL,p.minR);add(p.maxL,p.maxR);}
    }
};
// Worker-owned progressive overview. Fixed bin budget with pairwise
// coarsening; exact stereo extrema (no stride misses). Publication to UI
// must copy immutable snapshots off the callback. Fine zoom is handled by
// the shared PCM renderer on a cancellable worker, not by stretching bins.
template<std::size_t Capacity=8192>
class ProgressivePeaks final {
    static_assert(Capacity>=2&&Capacity%2==0);
public:
    struct View{Frame frames{},framesPerBin{};std::vector<StereoPeak> bins;};
    explicit ProgressivePeaks(Frame binWidth=256):width_(std::clamp<Frame>(binWidth,1,maxFrame)){}
    bool append(const float* l,const float* r,int n)noexcept{
        if(!l||!r||n<=0||n>maxFrame-frames_)return false;
        for(int i=0;i<n;++i){
            while(frames_/width_>=static_cast<Frame>(Capacity))coarsen();
            bins_[static_cast<std::size_t>(frames_/width_)].add(l[i],r[i]);++frames_;
        }
        return true;
    }
    View snapshot()const{
        const auto n=static_cast<std::size_t>(frames_?1+(frames_-1)/width_:0);
        return {frames_,width_,std::vector<StereoPeak>(bins_.begin(),bins_.begin()+n)};
    }
private:
    void coarsen()noexcept{
        for(std::size_t i=0;i<Capacity/2;++i){auto p=bins_[2*i];p.merge(bins_[2*i+1]);bins_[i]=p;}
        std::fill(bins_.begin()+Capacity/2,bins_.end(),StereoPeak{});width_*=2;
    }
    std::array<StereoPeak,Capacity> bins_{};
    Frame frames_{},width_;
};
} // namespace armix::editor
