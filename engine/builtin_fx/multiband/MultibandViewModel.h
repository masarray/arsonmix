// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MultibandBinding.h"
namespace armix::builtin_fx::multiband {
enum class Display : std::uint8_t { pre, post, overlay, spectralGr, history };
enum class Editor : std::uint8_t { compressor, limiter, expert, allBands };
enum class Param : std::uint8_t { threshold, ratio, range, attack, release, knee, makeup, mix, stereoLink };
struct Descriptor { double minimum,maximum,reset; bool logarithmic; };
inline constexpr Descriptor descriptor(Param p) noexcept {
    switch(p){
        case Param::threshold:return {-80.,0.,-24.,false};
        case Param::ratio:return {1.,100.,2.,true};
        case Param::range:return {-80.,0.,-12.,false};
        case Param::attack:return {.1,200.,20.,true};
        case Param::release:return {5.,3000.,120.,true};
        case Param::knee:return {0.,24.,6.,false};
        case Param::makeup:return {-24.,24.,0.,false};
        case Param::mix:case Param::stereoLink:return {0.,1.,1.,false};
    }
    return {0.,1.,0.,false};
}
inline double toNormalized(double v,Descriptor d) noexcept {
    v=std::clamp(v,d.minimum,d.maximum);
    return d.logarithmic?std::log(v/d.minimum)/std::log(d.maximum/d.minimum):(v-d.minimum)/(d.maximum-d.minimum);
}
inline double fromNormalized(double v,Descriptor d) noexcept {
    v=std::clamp(v,0.,1.);
    return d.logarithmic?d.minimum*std::pow(d.maximum/d.minimum,v):d.minimum+(d.maximum-d.minimum)*v;
}
// UI view state only. No binding is touched by navigation, and this class
// owns no accepted or DSP state. Build one transaction from caller's latest
// intended/accepted base; the owner coalesces pending gestures off RT.
class ViewModel {
public:
    bool select(std::size_t band) noexcept {if(band>=bands)return false;selected_=band;return true;}
    void display(Display d) noexcept {display_=d;}
    void editor(Editor e) noexcept {editor_=e;}
    std::size_t selected() const noexcept {return selected_;}
    Display display() const noexcept {return display_;}
    Editor editor() const noexcept {return editor_;}
    // A visible group boundary can move past dormant cuts. Reposition only
    // the hidden cuts that would violate ordering; never move another active cut.
    static bool moveBoundary(const Settings& base,Settings& result,std::size_t i,double raw,double maximum) noexcept {
        if(i>=3||!(base.splitMask&(1u<<i))||!std::isfinite(raw)||!std::isfinite(maximum))return false;
        constexpr double spacing=1.120001;
        int left=int(i)-1,right=int(i)+1;
        while(left>=0&&!(base.splitMask&(1u<<left)))--left;
        while(right<3&&!(base.splitMask&(1u<<right)))++right;
        const double lo=left>=0?base.crossover[std::size_t(left)]*std::pow(spacing,int(i)-left):20.*std::pow(spacing,int(i));
        const double hi=right<3?base.crossover[std::size_t(right)]/std::pow(spacing,right-int(i)):maximum/std::pow(spacing,2-int(i));
        if(lo>hi)return false;
        result=base;result.crossover[i]=std::clamp(raw,lo,hi);
        for(int j=int(i)-1;j>left;--j)result.crossover[std::size_t(j)]=std::min(result.crossover[std::size_t(j)],result.crossover[std::size_t(j+1)]/spacing);
        for(int j=int(i)+1;j<right;++j)result.crossover[std::size_t(j)]=std::max(result.crossover[std::size_t(j)],result.crossover[std::size_t(j-1)]*spacing);
        return true;
    }
    static bool edit(const Settings& base,Settings& result,std::size_t band,Param param,double raw,
                     bool limiter,std::uint8_t linkMask=0) noexcept {
        if(!activeBand(base.splitMask,band)||!std::isfinite(raw)||static_cast<unsigned>(param)>static_cast<unsigned>(Param::stereoLink))return false;
        if(limiter&&(param==Param::makeup||param==Param::mix||param==Param::stereoLink||param==Param::range))return false;
        auto get=[&](Band& b)->double&{
            auto& s=limiter?b.limiter:b.compressor;
            switch(param){
                case Param::threshold:return s.threshold;
                case Param::ratio:return s.ratio;
                case Param::range:return s.range;
                case Param::attack:return s.attackMs;
                case Param::release:return s.releaseMs;
                case Param::knee:return s.knee;
                case Param::makeup:return b.makeupDb;
                case Param::mix:return b.mix;
                case Param::stereoLink:return b.stereoLink;
            }
            return s.threshold;
        };
        auto next=base;const auto d=descriptor(param);const double old=get(next.band[band]);
        const double target=std::clamp(raw,d.minimum,d.maximum);
        const double delta=d.logarithmic?std::log(target/old):target-old;
        if(!std::isfinite(delta))return false;
        get(next.band[band])=target;
        for(std::size_t i=0;i<bands;++i){
            if(i==band||!activeBand(base.splitMask,i)||(linkMask&(1u<<i))==0)continue;
            auto& v=get(next.band[i]);
            v=std::clamp(d.logarithmic?v*std::exp(delta):v+delta,d.minimum,d.maximum);
        }
        result=next;return true;
    }
private:
    std::size_t selected_=0;
    Display display_=Display::pre;
    Editor editor_=Editor::compressor;
};
}
