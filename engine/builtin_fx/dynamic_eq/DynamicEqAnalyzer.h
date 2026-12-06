// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DynamicEqCore.h"
#include "../FxSpsc.h"
#include <atomic>
#include <complex>

namespace armix::builtin_fx::dynamic_eq {
inline constexpr std::size_t spectrumSize=2048;
struct SpectrumFrame {
    std::array<float,spectrumSize> preL{},preR{},postL{},postR{};
    std::uint32_t generation=0;
    double rate=0.;
};
// AUDIO producer / one CONTROL consumer. Captures only a contiguous window;
// overload drops visualization frames, never buffers or delays program PCM.
class AnalyzerTap final {
public:
    void enable(bool enabled) noexcept {
        const auto old=request_.load(std::memory_order_relaxed);
        if(bool(old&1u)!=enabled)request_.store((old+1u),std::memory_order_release);
    }
    void reset() noexcept { // stopped and unpublished only
        request_.store(0,std::memory_order_relaxed);generation_=0;used_=count_=0;
        SpectrumFrame f;while(queue_.pop(f)){}
    }
    void before(const float* l,const float* r,std::size_t n,double rate) noexcept {
        count_=0;
        const auto g=request_.load(std::memory_order_acquire);
        if(g!=generation_){generation_=g;used_=0;}
        if(!(g&1u)||!l||!r||l==r||!n)return;
        if(used_==0&&!queue_.canPush())return;
        frame_.generation=g;frame_.rate=rate;
        count_=std::min(n,spectrumSize-used_);
        for(std::size_t j=0;j<count_;++j){
            frame_.preL[used_+j]=static_cast<float>(detail::clean(l[j]));
            frame_.preR[used_+j]=static_cast<float>(detail::clean(r[j]));
        }
    }
    void after(const float* l,const float* r) noexcept {
        if(!count_)return;
        for(std::size_t j=0;j<count_;++j){
            frame_.postL[used_+j]=static_cast<float>(detail::clean(l[j]));
            frame_.postR[used_+j]=static_cast<float>(detail::clean(r[j]));
        }
        used_+=count_;count_=0;
        if(used_==spectrumSize){queue_.push(frame_);used_=0;}
    }
    bool latest(SpectrumFrame& out) noexcept {
        bool valid=false;SpectrumFrame f;
        const auto g=request_.load(std::memory_order_acquire);
        for(unsigned j=0;j<2&&queue_.pop(f);++j)
            if((g&1u)&&f.generation==g){out=f;valid=true;}
        return valid;
    }
private:
    std::atomic<std::uint32_t> request_{0};
    std::uint32_t generation_=0;
    std::size_t used_=0,count_=0;
    SpectrumFrame frame_{};
    armix::builtin_fx::FxSpsc<SpectrumFrame,2> queue_{};
};
struct Spectrum {
    std::array<float,spectrumSize/2+1> pre{},post{};
    double rate=0.;
    std::array<float,2> peak{};
};
// CONTROL only. One reusable FFT workspace, Hann window, independent stereo
// power average (anti-phase stereo must not disappear from the analyzer).
class SpectrumComputer final {
public:
    SpectrumComputer(){
        for(std::size_t i=0;i<spectrumSize;++i)
            window_[i]=.5-.5*std::cos(2.*pi*i/(spectrumSize-1));
        for(std::size_t i=0;i<spectrumSize/2;++i)
            roots_[i]=std::polar(1.,-2.*pi*i/spectrumSize);
    }
    void compute(const SpectrumFrame& f,Spectrum& s) noexcept {
        s.rate=f.rate;s.peak={};
        for(std::size_t j=0;j<spectrumSize;++j){
            s.peak[0]=std::max(s.peak[0],std::abs(f.postL[j]));
            s.peak[1]=std::max(s.peak[1],std::abs(f.postR[j]));
        }
        pair(f.preL,f.preR,s.pre);pair(f.postL,f.postR,s.post);
    }
private:
    using C=std::complex<double>;
    using Samples=std::array<float,spectrumSize>;
    using Bins=std::array<float,spectrumSize/2+1>;
    void pair(const Samples& l,const Samples& r,Bins& out) noexcept {
        for(std::size_t i=0;i<spectrumSize;++i)work_[i]=C(l[i],r[i])*window_[i];
        for(std::size_t i=1,j=0;i<spectrumSize;++i){
            std::size_t bit=spectrumSize>>1;
            for(;j&bit;bit>>=1)j^=bit;
            j^=bit;if(i<j)std::swap(work_[i],work_[j]);
        }
        for(std::size_t len=2;len<=spectrumSize;len*=2)
            for(std::size_t i=0;i<spectrumSize;i+=len)
                for(std::size_t j=0;j<len/2;++j){
                    const auto a=work_[i+j],b=work_[i+j+len/2]*roots_[j*spectrumSize/len];
                    work_[i+j]=a+b;work_[i+j+len/2]=a-b;
                }
        constexpr double norm=4./(spectrumSize-1);
        for(std::size_t i=0;i<out.size();++i){
            const auto a=work_[i],b=std::conj(work_[(spectrumSize-i)%spectrumSize]);
            const double edge=(i==0||i==spectrumSize/2)?.5:1.;
            // |L|^2+|R|^2=(|A|^2+|B|^2)/2.
            const double power=(std::norm(a)+std::norm(b))*.25*norm*norm*edge*edge;
            out[i]=static_cast<float>(10.*std::log10(std::max(1.e-12,power)));
        }
    }
    std::array<double,spectrumSize> window_{};
    std::array<C,spectrumSize/2> roots_{};
    std::array<C,spectrumSize> work_{};
};
} // namespace armix::builtin_fx::dynamic_eq
