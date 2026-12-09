// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PreparedSpeakerSystem.h"

namespace armix::lms {
// One linked stereo input EQ. Coefficients and immutable signature are prepared
// on CONTROL. Filter delay states belong exclusively to the audio callback.
class PreparedInputPeq final {
    const double rate_;
    const std::vector<ParametricBand> specs_;
    std::array<Biquad,8> left_{},right_{};
    std::size_t count_=0;
public:
    PreparedInputPeq(double rate,const std::vector<ParametricBand>& specs):rate_(rate),specs_(specs){
        for(const auto& b:specs_)if(b.enabled&&b.gainDb!=0.&&count_<left_.size()){
            left_[count_]=right_[count_]=Biquad::peak(rate,b.frequencyHz,b.q,b.gainDb);++count_;
        }
    }
    bool matches(double rate,const std::vector<ParametricBand>& specs)const noexcept{return rate_==rate&&specs_==specs;}
    bool active()const noexcept{return count_!=0;}
    void sample(float& l,float& r)noexcept{
        if(!active())return;
        l=std::isfinite(l)?l:0.f;r=std::isfinite(r)?r:0.f;
        for(std::size_t i=0;i<count_;++i){l=left_[i].process(l);r=right_[i].process(r);}
    }
    // One pass, bounded 128-sample transition. Empty EQ is exact dry.
    static void render(PreparedInputPeq& next,PreparedInputPeq* old,int& fade,int length,float* l,float* r,int n)noexcept{
        for(int i=0;i<n;++i){
            float a=l[i],b=r[i];
            next.sample(a,b);
            if(old&&fade<length){
                float x=l[i],y=r[i];old->sample(x,y);
                const float u=float(++fade)/float(length);
                a=x+(a-x)*u;b=y+(b-y)*u;
            }
            l[i]=a;r[i]=b;
        }
    }
};
}
