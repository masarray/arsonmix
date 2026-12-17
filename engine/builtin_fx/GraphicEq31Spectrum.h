// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "GraphicEq31Core.h"
#include "FxSpsc.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <numbers>

namespace armix::builtin_fx {
// Post-EQ telemetry, never a DSP input. Start/stop is a publication epoch
// so a reopened editor cannot display samples left by the prior view.
class GraphicEq31SpectrumTap final {
public:
    static constexpr std::size_t chunkFrames=128;
    struct Chunk {
        unsigned epoch=0;
        double rate=0;
        std::uint64_t start=0;
        std::array<float,chunkFrames> left{},right{};
    };
    void setRequested(bool enabled) noexcept {
        const auto old=request_.load(std::memory_order_relaxed);
        if(bool(old&1u)!=enabled)request_.store(old+1u,std::memory_order_release);
    }
    unsigned epoch() const noexcept {return request_.load(std::memory_order_acquire);}
    void push(const float* left,const float* right,int frames,double rate) noexcept {
        const auto requested=epoch();
        if(!(requested&1u))return;
        if(pending_.epoch!=requested||pending_.rate!=rate) {
            pending_.epoch=requested;pending_.rate=rate;position_=0;cursor_=0;
        }
        for(int i=0;i<frames;++i){
            pending_.left[position_]=left[i];pending_.right[position_]=right[i];
            if(++position_==chunkFrames){
                pending_.start=cursor_;cursor_+=chunkFrames;
                (void)queue_.push(pending_); // full queue drops samples, never audio
                position_=0;
            }
        }
    }
    bool pop(Chunk& chunk) noexcept {return queue_.pop(chunk);}
private:
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::atomic<unsigned> request_{0};
    FxSpsc<Chunk,64> queue_;
    Chunk pending_;
    std::size_t position_=0;
    std::uint64_t cursor_=0;
};

class GraphicEq31Spectrum final {
public:
    static constexpr std::size_t n=8192;
    using Bands=std::array<float,graphicEq31Hz.size()>;
    GraphicEq31Spectrum(){
        for(std::size_t i=0;i<n;++i){
            window_[i]=.5f-.5f*std::cos(2.f*std::numbers::pi_v<float>*static_cast<float>(i)/static_cast<float>(n));
            auto v=i;
            for(std::size_t bit=n>>1;bit;bit>>=1){if(v&1u)reverse_[i]|=bit;v>>=1;}
        }
        for(std::size_t i=0;i<n/2;++i){
            const auto angle=-2.f*std::numbers::pi_v<float>*static_cast<float>(i)/static_cast<float>(n);
            roots_[i]={std::cos(angle),std::sin(angle)};
        }
        for(std::size_t i=0;i<graphicEq31Hz.size()-1;++i)
            edges_[i]=std::sqrt(graphicEq31Hz[i]*graphicEq31Hz[i+1]);
        edges_.back()=graphicEq31Hz.back()*std::exp2(1./6.);
    }
    bool poll(GraphicEq31SpectrumTap& tap,Bands& bands){
        GraphicEq31SpectrumTap::Chunk chunk;
        const auto expected=tap.epoch();
        if(epoch_!=expected){
            epoch_=expected;rate_=0.;count_=0;write_=0;
        }
        bool fresh=false;
        for(int i=0;i<64&&tap.pop(chunk);++i){
            if(chunk.epoch!=expected||!(expected&1u))continue;
            if(chunk.rate!=rate_||chunk.start!=next_){count_=0;write_=0;rate_=chunk.rate;}
            next_=chunk.start+chunk.left.size();
            for(std::size_t j=0;j<chunk.left.size();++j){
                samples_[write_]={finite(chunk.left[j]),finite(chunk.right[j])};
                write_=(write_+1)%n;
            }
            count_=std::min(n,count_+chunk.left.size());fresh=true;
        }
        if(!fresh||count_!=n||!(rate_>0.))return false;
        for(std::size_t i=0;i<n;++i) scratch_[reverse_[i]]=samples_[(write_+i)%n]*window_[i];
        for(std::size_t size=2;size<=n;size*=2)
            for(std::size_t base=0;base<n;base+=size)
                for(std::size_t j=0;j<size/2;++j){
                    const auto a=scratch_[base+j];
                    const auto b=scratch_[base+j+size/2]*roots_[j*(n/size)];
                    scratch_[base+j]=a+b;scratch_[base+j+size/2]=a-b;
                }
        Bands power{};
        std::size_t band=0;
        constexpr auto scale=8.f/(3.f*float(n)*float(n)); // Hann energy, tone amplitude referenced
        for(std::size_t k=1;k<n/2;++k){
            const auto hz=static_cast<double>(k)*rate_/static_cast<double>(n);
            if(hz<graphicEq31Hz.front()*std::exp2(-1./6.))continue;
            while(band<edges_.size()&&hz>=edges_[band])++band;
            if(band==edges_.size())break;
            // Re+iIm stores L+iR. The paired-bin energy is L²+R², no cancellation.
            power[band]+=(std::norm(scratch_[k])+std::norm(scratch_[n-k]))*scale;
        }
        for(std::size_t i=0;i<bands.size();++i)
            bands[i]=std::clamp(10.f*std::log10(std::max(power[i],1.e-8f)),-72.f,0.f);
        return true;
    }
private:
    static float finite(float x) noexcept {return std::isfinite(x)?std::clamp(x,-1024.f,1024.f):0.f;}
    std::array<float,n> window_{};
    std::array<std::size_t,n> reverse_{};
    std::array<std::complex<float>,n> samples_{},scratch_{};
    std::array<std::complex<float>,n/2> roots_{};
    std::array<double,graphicEq31Hz.size()> edges_{};
    unsigned epoch_=0;
    double rate_=0.;
    std::size_t count_=0,write_=0;
    std::uint64_t next_=0;
};
} // namespace armix::builtin_fx
