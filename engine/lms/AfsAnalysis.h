// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numbers>
#include <optional>
#include "AfsSettings.h"

namespace armix::lms::afs {
// Non-RT-only analysis. One fixed FFT workspace, no heap or GUI dependency.
// Baseline candidate detector, not a claim of AFS2 equivalence.
class Analysis final {
public:
    static constexpr std::size_t size=4096,hop=512,bins=128,half=size/2;
    using Spectrum=std::array<float,bins>;
    struct Candidate {double hz{},growthDb{},levelDb{},uncertaintyHz{};};
    struct Result {Spectrum spectrum{};std::optional<Candidate> candidate;bool ready=false;};
private:
    std::array<std::array<float,size>,2> pcm_{};
    std::array<float,size> window_{};
    std::array<std::complex<float>,size> fft_{},twiddle_{};
    std::array<std::size_t,size> reverse_{};
    std::array<std::array<float,half+1>,2> magnitude_{};
    std::size_t cursor_=0,filled_=0;
    double rate_=48000.;
    struct Track {double hz{},first{},last{},growth{};unsigned frames{};};
    std::array<Track,2> track_{};
    struct DisplayBin {std::size_t lo{},hi{},nearest{};float mix{};};
    std::array<DisplayBin,bins> mapping_{};
    struct ProgramBand {std::size_t lo{},hi{};float center{},core{},edge{};};
    std::array<ProgramBand,bins> programBands_{};
    static double db(double x) noexcept {return 20.*std::log10(std::max(1.e-9,x));}
    void transform(unsigned side) noexcept {
        for(std::size_t i=0;i<size;++i)fft_[reverse_[i]]={pcm_[side][(cursor_+i)%size]*window_[i],0.f};
        for(std::size_t len=2;len<=size;len*=2)for(std::size_t i=0;i<size;i+=len)for(std::size_t j=0;j<len/2;++j){
            const auto a=fft_[i+j],b=fft_[i+j+len/2]*twiddle_[j*(size/len)];
            fft_[i+j]=a+b;fft_[i+j+len/2]=a-b;
        }
        for(std::size_t k=0;k<=half;++k)magnitude_[side][k]=std::abs(fft_[k])*float((k==0||k==half?2.:4.)/size);
    }
    std::optional<Candidate> detect(unsigned side,Options policy) noexcept {
        const auto& m=magnitude_[side];const auto step=rate_/size;
        const auto lo=std::max<std::size_t>(5,static_cast<std::size_t>(std::ceil(policy.lowHz()/step)));
        const auto hi=std::min<std::size_t>(half-6,static_cast<std::size_t>(std::floor(std::min(policy.highHz(),rate_*.45)/step)));
        if(lo>hi)return {};
        // Strongest *prominent* local peak, independently for each channel.
        std::size_t best=0;double bestLevel=-120.;
        for(std::size_t k=lo;k<=hi;++k){
            if(m[k]<=m[k-1]||m[k]<m[k+1])continue;
            const auto level=db(m[k]);if(level< -45.||level<=bestLevel)continue;
            double floor=0.;for(int j=3;j<=5;++j)floor+=m[k-j]+m[k+j];
            if(level-db(floor/6.)<(18.-2.*policy.profile))continue;
            best=k;bestLevel=level;
        }
        auto& t=track_[side];if(!best){t={};return {};}
        const double a=db(m[best-1]),b=db(m[best]),c=db(m[best+1]),den=a-2.*b+c;
        const double offset=den< -1.e-6?std::clamp(.5*(a-c)/den,-.5,.5):0.;
        const double hz=(best+offset)*step,level=b-.25*(a-c)*offset;
        if(!t.frames||std::abs(hz-t.hz)>std::max(step*.45,hz*.003)||level<t.last-1.5){t={hz,level,level,0.,1};return {};}
        t.hz=hz;t.growth+=std::clamp(level-t.last,0.,3.);t.last=level;++t.frames;
        // Require growth over a finite recent observation, not mere sustain.
        if(t.frames>16){t={hz,level,level,0.,1};return {};}
        const double growth=7.-policy.profile+2.*(1-policy.sensitivity);
        if(t.frames>=unsigned(5-policy.profile)&&level-t.first>=growth&&t.growth>=growth&&level> -30.+6.*(1-policy.sensitivity)){
            Candidate out{hz,level-t.first,level,std::max(.5,step*.2)};t={hz,level,level,0.,1};return out;
        }
        return {};
    }
public:
    Analysis() noexcept {
        for(std::size_t i=0;i<size;++i){
            window_[i]=float(.5-.5*std::cos(2.*std::numbers::pi*i/size));
            twiddle_[i]=std::polar(1.f,float(-2.*std::numbers::pi*i/size));
            std::size_t v=i,r=0;for(std::size_t n=size;n>1;n/=2){r=(r<<1)|(v&1U);v>>=1;}reverse_[i]=r;
        }
        reset(48000.);
    }
    void reset(double rate) noexcept {
        rate_=std::isfinite(rate)?std::clamp(rate,8000.,384000.):48000.;cursor_=filled_=0;track_={};
        const double maxHz=std::min(20000.,rate_*.5),step=rate_/size;
        for(std::size_t i=0;i<bins;++i){
            const auto low=20.*std::pow(maxHz/20.,std::max(0.,double(i)-.5)/(bins-1));
            const auto high=20.*std::pow(maxHz/20.,std::min(double(bins-1),double(i)+.5)/(bins-1));
            const auto k=20.*std::pow(maxHz/20.,double(i)/(bins-1))/step;
            const auto j=std::min(half-1,static_cast<std::size_t>(k));
            mapping_[i]={std::min(half,static_cast<std::size_t>(std::ceil(low/step))),std::min(half,static_cast<std::size_t>(std::floor(high/step))),j,float(std::clamp(k-j,0.,1.))};
            // Overlapping 1/6-octave energy bands; minimum width covers the Hann main lobe.
            const double core=std::max(1.5,k*(std::pow(2.,1./12.)-1.)),edge=core*1.7;
            programBands_[i]={std::size_t(std::max(1.,std::floor(k-edge))),std::min(half-1,std::size_t(std::ceil(k+edge))),float(k),float(core),float(edge)};
        }
    }
    // AFS presentation ONLY, after push() reports ready. Reuse its FFT; detector,
    // quiet recovery and shared PEQ peak-bin semantics are intentionally unchanged.
    // Integrate power across each overlapping band, compensate Hann ENBW (1.5 bins),
    // and express as sine-peak-equivalent dBFS. Max of L/R preserves anti-phase audio.
    Spectrum programSpectrum() const noexcept {
        Spectrum out{};
        for(std::size_t i=0;i<bins;++i){
            const auto& band=programBands_[i];double power=0.;
            for(const auto& side:magnitude_){double sum=0.;
                for(auto k=band.lo;k<=band.hi;++k){const double d=std::abs(double(k)-band.center);
                    const double w=std::clamp((band.edge-d)/(band.edge-band.core),0.,1.);
                    const double m=side[k];sum+=w*m*m;}
                power=std::max(power,sum/1.5);
            }
            out[i]=float(std::clamp(10.*std::log10(std::max(1.e-9,power)),-90.,0.));
        }
        return out;
    }
    Spectrum displayWindow(const std::array<float,size>& l,const std::array<float,size>* r) noexcept {
        cursor_=0;for(std::size_t i=0;i<size;++i)pcm_[0][i]=std::isfinite(l[i])?l[i]:0.f;
        transform(0);if(r){for(std::size_t i=0;i<size;++i)pcm_[1][i]=std::isfinite((*r)[i])?(*r)[i]:0.f;transform(1);}
        Spectrum out{};for(std::size_t i=0;i<bins;++i){const auto& m=mapping_[i];float v=0.f;
            for(unsigned side=0;side<(r?2u:1u);++side){const auto& mag=magnitude_[side];if(m.lo<=m.hi){for(auto k=m.lo;k<=m.hi;++k)v=std::max(v,mag[k]);}else v=std::max(v,std::lerp(mag[m.nearest],mag[m.nearest+1],m.mix));}
            out[i]=float(std::clamp(db(v),-90.,0.));
        }return out;
    }
    Result push(const std::array<float,hop>& l,const std::array<float,hop>& r,bool candidates,bool display=true,Options policy={}) noexcept {
        Result out;out.spectrum.fill(-90.f);
        for(std::size_t i=0;i<hop;++i){pcm_[0][cursor_]=std::isfinite(l[i])?l[i]:0.f;pcm_[1][cursor_]=std::isfinite(r[i])?r[i]:0.f;cursor_=(cursor_+1)%size;}
        filled_=std::min(size,filled_+hop);if(filled_<size||(!candidates&&!display))return out;
        transform(0);transform(1);out.ready=true;
        // Peak-amplitude spectrum (dBFS), max of independent channels. Not band power.
        if(display)for(std::size_t i=0;i<bins;++i){
            const auto& m=mapping_[i];float value=0.f;
            if(m.lo<=m.hi){for(auto k=m.lo;k<=m.hi;++k)value=std::max(value,std::max(magnitude_[0][k],magnitude_[1][k]));}
            else for(const auto& side:magnitude_)value=std::max(value,std::lerp(side[m.nearest],side[m.nearest+1],m.mix));
            out.spectrum[i]=float(std::clamp(db(value),-90.,0.));
        }
        if(candidates){auto l=detect(0,policy),r=detect(1,policy);out.candidate=l&&r?(l->growthDb>=r->growthDb?l:r):(l?l:r);}else track_={};
        return out;
    }
};
} // namespace armix::lms::afs
