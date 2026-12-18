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
    static constexpr std::size_t chunkFrames=128, queueChunks=128;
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
    FxSpsc<Chunk,queueChunks> queue_;
    Chunk pending_;
    std::size_t position_=0;
    std::uint64_t cursor_=0;
};

class GraphicEq31Spectrum final {
public:
    static constexpr std::size_t n=8192;
    using Bands=std::array<float,graphicEq31Hz.size()>;
    GraphicEq31Spectrum(){
        for(std::size_t i=0;i+1<graphicEq31Hz.size();++i)
            edges_[i]=std::sqrt(graphicEq31Hz[i]*graphicEq31Hz[i+1]);
        edges_.back()=graphicEq31Hz.back()*std::exp2(1./6.);
    }
    bool poll(GraphicEq31SpectrumTap& tap,Bands& bands){
        GraphicEq31SpectrumTap::Chunk chunk;
        const auto expected=tap.epoch();
        if(epoch_!=expected){epoch_=expected;next_=0;resetInput(0.);}
        bool fresh=false;
        for(std::size_t i=0;i<GraphicEq31SpectrumTap::queueChunks&&tap.pop(chunk);++i){
            if(chunk.epoch!=expected||!(expected&1u)||!std::isfinite(chunk.rate)||chunk.rate<8000.||chunk.rate>384000.)continue;
            if(chunk.rate!=rate_||chunk.start!=next_)resetInput(chunk.rate);
            next_=chunk.start+chunk.left.size();
            for(std::size_t j=0;j<chunk.left.size();++j){
                const std::complex<float> sample{finite(chunk.left[j]),finite(chunk.right[j])};
                wide_.push(sample);
                // UI-only anti-alias filter. Four 400 Hz poles allow a compact
                // decimated transform without folding high frequencies into bass.
                auto filtered=sample;
                for(auto& stage:lowPass_){stage+=bassAlpha_*(filtered-stage);filtered=stage;}
                if(++phase_==decimation_){phase_=0;bass_.push(filtered);++freshBass_;}
            }
            // Keep subnormal filter tails off the UI thread after silence.
            for(auto& stage:lowPass_)
                if(std::abs(stage.real())+std::abs(stage.imag())<1.e-20f)stage=Stereo{};
            fresh=true;
        }
        if(!fresh||!wide_.ready()||!(rate_>0.))return false;
        Bands power{};
        wide_.measure(rate_,edges_,bassBands,bands.size(),power);
        // Resolve adjacent one-third-octave bass bands on their own grid.
        // An 8192-sample wide FFT at 48k has no bin in the 20 Hz band.
        // Lowest bands fill independently; wideband can appear immediately.
        if(bass_.ready()&&(!bassValid_||freshBass_>=160)){
            bassPower_.fill(0.f);
            bass_.measure(rate_/double(decimation_),edges_,0,bassBands,bassPower_);
            for(std::size_t i=0;i<bassBands;++i)bassPower_[i]*=bassCompensation_[i];
            bassValid_=true;freshBass_=0;
        }
        if(bassValid_)std::copy_n(bassPower_.begin(),bassBands,power.begin());
        for(std::size_t i=0;i<bands.size();++i)
            bands[i]=std::clamp(10.f*std::log10(std::max(power[i],1.e-8f)),-72.f,0.f);
        return true;
    }
private:
    using Stereo=std::complex<float>;
    static constexpr std::size_t bassBands=8; // 20 through 100 Hz
    template <std::size_t Size> class WindowedFft final {
    public:
        WindowedFft(){
            for(std::size_t i=0;i<Size;++i){
                window_[i]=.5f-.5f*std::cos(2.f*std::numbers::pi_v<float>*static_cast<float>(i)/static_cast<float>(Size));
                auto v=i;
                for(std::size_t bit=Size>>1;bit;bit>>=1){if(v&1u)reverse_[i]|=bit;v>>=1;}
            }
            for(std::size_t i=0;i<Size/2;++i){
                const auto angle=-2.f*std::numbers::pi_v<float>*static_cast<float>(i)/static_cast<float>(Size);
                roots_[i]={std::cos(angle),std::sin(angle)};
            }
        }
        void clear() noexcept {write_=0;count_=0;}
        bool ready() const noexcept {return count_==Size;}
        void push(Stereo sample) noexcept {
            samples_[write_]=sample;write_=(write_+1)%Size;
            if(count_<Size)++count_;
        }
        void measure(double rate,const std::array<double,graphicEq31Hz.size()>& edges,
                     std::size_t first,std::size_t last,Bands& power) noexcept {
            for(std::size_t i=0;i<Size;++i)scratch_[reverse_[i]]=samples_[(write_+i)%Size]*window_[i];
            for(std::size_t size=2;size<=Size;size*=2)
                for(std::size_t base=0;base<Size;base+=size)
                    for(std::size_t j=0;j<size/2;++j){
                        const auto a=scratch_[base+j];
                        const auto b=scratch_[base+j+size/2]*roots_[j*(Size/size)];
                        scratch_[base+j]=a+b;scratch_[base+j+size/2]=a-b;
                    }
            constexpr auto scale=8.f/(3.f*float(Size)*float(Size));
            const auto low=first==0?graphicEq31Hz.front()*std::exp2(-1./6.):edges[first-1];
            const auto hzPerBin=rate/double(Size);
            auto band=first;
            for(auto k=std::max<std::size_t>(1,static_cast<std::size_t>(std::ceil(low/hzPerBin)));k<Size/2;++k){
                const auto hz=double(k)*hzPerBin;
                while(band<last&&hz>=edges[band])++band;
                if(band==last)break;
                // Re+iIm stores L+iR. Paired-bin energy is L²+R², no cancellation.
                power[band]+=(std::norm(scratch_[k])+std::norm(scratch_[Size-k]))*scale;
            }
        }
    private:
        std::array<float,Size> window_{};
        std::array<std::size_t,Size> reverse_{};
        std::array<Stereo,Size> samples_{},scratch_{};
        std::array<Stereo,Size/2> roots_{};
        std::size_t write_=0,count_=0;
    };
    void resetInput(double rate) noexcept {
        wide_.clear();bass_.clear();lowPass_.fill(Stereo{});
        bassValid_=false;phase_=0;freshBass_=0;rate_=rate;
        if(!(rate>0.))return;
        decimation_=std::max(1u,static_cast<unsigned>(std::lround(rate/4800.)));
        constexpr auto tau=2.*std::numbers::pi;
        bassAlpha_=float(-std::expm1(-tau*400./rate));
        const auto a=double(bassAlpha_);
        for(std::size_t i=0;i<bassBands;++i){
            const auto sinHalf=std::sin(.5*tau*graphicEq31Hz[i]/rate);
            const auto inversePower=1.+4.*(1.-a)*sinHalf*sinHalf/(a*a);
            const auto two=inversePower*inversePower;
            bassCompensation_[i]=float(two*two);
        }
    }
    static float finite(float x) noexcept {return std::isfinite(x)?std::clamp(x,-1024.f,1024.f):0.f;}
    WindowedFft<n> wide_;
    WindowedFft<4096> bass_;
    std::array<double,graphicEq31Hz.size()> edges_{};
    std::array<float,bassBands> bassCompensation_{};
    std::array<Stereo,4> lowPass_{};
    Bands bassPower_{};
    unsigned epoch_=0,phase_=0,decimation_=1;
    float bassAlpha_=0.f;
    bool bassValid_=false;
    std::size_t freshBass_=0;
    double rate_=0.;
    std::uint64_t next_=0;
};
} // namespace armix::builtin_fx
