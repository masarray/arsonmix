// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../FxSpsc.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
namespace armix::builtin_fx::multiband {
inline constexpr std::size_t fftSize=2048,fftBins=fftSize/2+1;
struct SpectrumFrame {
    std::array<std::array<float,fftSize>,4> pcm{}; // stereo pre/post, no mono cancellation
    std::uint64_t generation=0,revision=0,firstSample=0;
    double rate=0.; bool dry=false;
};
class SpectrumCapture final {
public:
    // AUDIO only. Never publish a mixed revision or a partial frame.
    bool begin(std::uint64_t generation,std::uint64_t revision,double rate,
               std::uint64_t position,bool enabled,bool dry) noexcept {
        if(!enabled){used_=0;return false;}
        if(frame_.generation!=generation||frame_.revision!=revision||
           frame_.rate!=rate||frame_.dry!=dry||frame_.firstSample+used_!=position)used_=0;
        if(!used_){frame_.generation=generation;frame_.revision=revision;frame_.rate=rate;
            frame_.firstSample=position;frame_.dry=dry;}
        return true;
    }
    void observe(const std::array<double,2>& pre,const std::array<double,2>& post) noexcept {
        frame_.pcm[0][used_]=static_cast<float>(pre[0]);frame_.pcm[1][used_]=static_cast<float>(pre[1]);
        frame_.pcm[2][used_]=static_cast<float>(post[0]);frame_.pcm[3][used_]=static_cast<float>(post[1]);
        if(++used_==fftSize){
            (void)queue_.push(frame_); // lossy meter, never backpressure PCM
            frame_.firstSample+=fftSize;used_=0;
        }
    }
    bool poll(SpectrumFrame& out) noexcept {
        bool found=false;for(unsigned i=0;i<4&&queue_.pop(out);++i)found=true;return found;
    }
private:
    FxSpsc<SpectrumFrame,4> queue_{};
    SpectrumFrame frame_{};
    std::size_t used_=0;
};
struct Spectra {
    std::array<float,fftBins> pre{},post{};
    std::uint64_t generation=0,revision=0,firstSample=0;
    double rate=0.; bool dry=false;
};
// UI/control only. Hann, coherent amplitude correction and stereo power mean.
class SpectrumAnalysis final {
public:
    Spectra analyze(const SpectrumFrame& f) noexcept {
        Spectra out;out.generation=f.generation;out.revision=f.revision;
        out.firstSample=f.firstSample;out.rate=f.rate;out.dry=f.dry;
        for(unsigned tap=0;tap<2;++tap){
            power_.fill(0.);
            for(unsigned c=0;c<2;++c){
                for(std::size_t i=0;i<fftSize;++i)work_[i]=double(f.pcm[tap*2+c][i])*window_[i];
                transform();
                for(std::size_t i=0;i<fftBins;++i){
                    const double scale=(i==0||i==fftSize/2?1.:2.)/sumWindow_;
                    power_[i]+=.5*std::norm(work_[i])*scale*scale;
                }
            }
            auto& dest=tap?out.post:out.pre;
            for(std::size_t i=0;i<fftBins;++i)dest[i]=static_cast<float>(10.*std::log10(std::max(1.e-12,power_[i])));
        }
        return out;
    }
    SpectrumAnalysis() noexcept {
        constexpr double twoPi=6.2831853071795864769;
        for(std::size_t i=0;i<fftSize;++i){
            window_[i]=.5-.5*std::cos(twoPi*double(i)/double(fftSize-1));sumWindow_+=window_[i];
            twiddle_[i]=std::polar(1.,-twoPi*double(i)/double(fftSize));
        }
    }
private:
    void transform() noexcept {
        for(std::size_t i=1,j=0;i<fftSize;++i){
            std::size_t bit=fftSize>>1;for(;j&bit;bit>>=1)j^=bit;j^=bit;
            if(i<j)std::swap(work_[i],work_[j]);
        }
        for(std::size_t len=2;len<=fftSize;len<<=1)
            for(std::size_t i=0;i<fftSize;i+=len)
                for(std::size_t j=0;j<len/2;++j){
                    const auto u=work_[i+j],v=work_[i+j+len/2]*twiddle_[j*(fftSize/len)];
                    work_[i+j]=u+v;work_[i+j+len/2]=u-v;
                }
    }
    std::array<double,fftSize> window_{};
    std::array<std::complex<double>,fftSize> work_{},twiddle_{};
    std::array<double,fftBins> power_{};
    double sumWindow_=0.;
};
}
