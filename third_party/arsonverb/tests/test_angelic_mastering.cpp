// SPDX-License-Identifier: AGPL-3.0-only
// Offline acoustic mastering: dense coherent response and band energy,
// level-constrained preset search. No analysis code in the audio callback.
// Fixed time-invariant probe with ModDepth=0, Duck=0; no listening claim.
#include <arverb/Reverb.hpp>
#include "../../../engine/builtin_fx/ReverbSisFactoryPrograms.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <vector>
namespace {
constexpr double pi=3.14159265358979323846;
using C=std::complex<double>;
using P=arverb::Parameter;
void check(bool ok,const char* what) {
    if(!ok){std::fprintf(stderr,"ANGELIC MASTERING FAIL: %s\n",what);std::abort();}
}
void fft(std::vector<C>& x) {
    const std::size_t n=x.size();
    for(std::size_t i=1,j=0;i<n;++i) {
        std::size_t bit=n>>1;
        for(;j&bit;bit>>=1)j^=bit;
        j^=bit;
        if(i<j)std::swap(x[i],x[j]);
    }
    for(std::size_t len=2;len<=n;len<<=1) {
        const C step=std::polar(1.,-2.*pi/double(len));
        for(std::size_t i=0;i<n;i+=len) {
            C w=1.;
            for(std::size_t j=0;j<len/2;++j) {
                const C a=x[i+j],b=w*x[i+j+len/2];
                x[i+j]=a+b;x[i+j+len/2]=a-b;w*=step;
            }
        }
    }
}
struct Result {double wetEnergy=0.,sideEnergy=0.,minP05=0.,minBand=0.,maxBand=0.,minFine=0.,density=0.;};
Result measure(int fs,float delay,float size,unsigned profile=6u) {
    const auto& preset=armix::builtin_fx::reverbSisFactoryPrograms.back();
    arverb::Engine e;
    for(std::size_t i=0;i<preset.values.size();++i)e.setParameter(static_cast<P>(i),preset.values[i]);
    e.setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));e.setVoicing(profile);
    e.setParameter(P::Mix,1.f);e.setParameter(P::DuckAmount,0.f);
    e.setParameter(P::ModDepthMs,0.f);e.setParameter(P::PreDelayMs,delay);
    e.setParameter(P::Size,size);e.prepare(fs,true);
    const int total=5*fs;std::size_t nfft=1;while(nfft<std::size_t(total))nfft<<=1;
    std::vector<C> h(nfft);
    std::array<float,128> l{},r{},a{},b{};
    Result result;
    double endEnergy=0.;
    for(int pos=0;pos<total;pos+=128) {
        l.fill(0.f);r.fill(0.f);if(pos==0)l[0]=r[0]=.5f;
        const int n=std::min(128,total-pos);
        e.process(l.data(),r.data(),a.data(),b.data(),n);
        for(int j=0;j<n;++j) {
            const double m=double(a[j])+b[j],s=double(a[j])-b[j];
            check(std::isfinite(m)&&std::isfinite(s),"finite impulse");
            h[pos+j]=m;result.wetEnergy+=m*m;result.sideEnergy+=s*s;
            if(pos+j>total-fs/4)endEnergy+=m*m;
        }
    }
    check(h[0]==C{}&&result.wetEnergy>1e-8&&result.sideEnergy>1e-8,"wet onset and energy");
    check(endEnergy<result.wetEnergy*1e-5,"capture sufficiently long for finite IR");
    // Approximate NED at 200ms (20ms window), compare candidates on equal footing.
    const int start=fs/5,n=fs/50;double mean=0.,var=0.;
    for(int j=0;j<n;++j)mean+=h[start+j].real();mean/=n;
    for(int j=0;j<n;++j){const double v=h[start+j].real()-mean;var+=v*v;}
    const double sd=std::sqrt(var/n);check(sd>0.,"density nonzero");
    int beyond=0;for(int j=0;j<n;++j)if(std::abs(h[start+j].real()-mean)>sd)++beyond;
    result.density=double(beyond)/n/.3173105079;
    fft(h);
    result.minP05=result.minBand=result.minFine=std::numeric_limits<double>::infinity();
    result.maxBand=-result.minBand;
    // Sixth-octave bands, equal log-frequency weighting, not bin-count
    // weighting that would let high frequencies dominate the score.
    for(double mix:{.28,.50,.65}) {
        const double dg=1.-mix*mix*mix,q=std::clamp(2.*mix-1.,0.,1.);
        const double wg=std::sin(pi*.5*mix)*(1.+.5*q*q*(3.-2.*q))/1.5;
        std::vector<double> bands;
        for(double lo=100.;lo<8000.;lo*=std::pow(2.,1./6.)) {
            const double hi=std::min(8000.,lo*std::pow(2.,1./6.));
            const int a0=int(std::ceil(lo*nfft/fs)),b0=int(std::ceil(hi*nfft/fs));
            if(b0<=a0)continue;
            double sum=0.;
            for(int k=a0;k<b0;++k) {
                const double mag2=std::norm(C(dg)+wg*h[k])/(dg*dg);
                sum+=mag2;
                result.minFine=std::min(result.minFine,10.*std::log10(std::max(mag2,1e-24)));
            }
            bands.push_back(10.*std::log10(std::max(sum/(b0-a0),1e-24)));
        }
        check(bands.size()>30,"complete band coverage");
        std::sort(bands.begin(),bands.end());
        result.minBand=std::min(result.minBand,bands.front());
        result.maxBand=std::max(result.maxBand,bands.back());
        result.minP05=std::min(result.minP05,bands[std::size_t(.05*(bands.size()-1))]);
    }
    check(std::isfinite(result.minFine)&&std::isfinite(result.minP05),"finite dense response");
    return result;
}
}
int main() {
    // Only existing controls: no engine tuning at runtime, no gain cheating.
    // Baseline ID=0; search all combinations on all three rates.
    constexpr std::array<float,3> delays{{38.f,32.f,44.f}},sizes{{1.05f,.95f,1.15f}};
    std::array<Result,3> base{};
    constexpr std::array<int,3> rates{{44100,48000,96000}};
    double best=-std::numeric_limits<double>::infinity();int winner=-1;
    for(int id=0;id<9;++id) {
        const float delay=delays[id/3],size=sizes[id%3];
        bool eligible=true;double score=std::numeric_limits<double>::infinity();
        for(std::size_t k=0;k<rates.size();++k) {
            const auto r=measure(rates[k],delay,size);
            if(id==0)base[k]=r;
            const double wetDb=10.*std::log10(r.wetEnergy/base[k].wetEnergy);
            const double sideDb=10.*std::log10(r.sideEnergy/base[k].sideEnergy);
            // Preserve level, stereo energy and 200ms density; forbid worse
            // band peak or 1/6-octave minimum by >0.5 dB. Fine notch
            // is reported separately; a single bin is not perceptual score.
            eligible &= std::abs(wetDb)<=1. && std::abs(sideDb)<=1.5 &&
                r.density>=base[k].density-.08 && r.maxBand<=base[k].maxBand+.5 &&
                r.minBand>=base[k].minBand-.5;
            score=std::min(score,r.minP05);
            std::printf("MASTER id=%d fs=%d delay=%.1f size=%.2f wetDb=%.3f sideDb=%.3f p05Band=%.3f minBand=%.3f maxBand=%.3f minFine=%.3f ned200=%.4f\n",
                id,rates[k],delay,size,wetDb,sideDb,r.minP05,r.minBand,r.maxBand,r.minFine,r.density);
        }
        std::printf("MASTER candidate=%d eligible=%d score=%.4f\n",id,int(eligible),score);
        if(eligible&&score>best){best=score;winner=id;}
    }
    check(winner>=0,"baseline eligible");
    std::printf("MASTER selected=%d delay=%.1f size=%.2f score=%.4f (offline diagnostic, not automatic preset mutation)\n",
        winner,delays[winner/3],sizes[winner%3],best);
    std::puts("PASS Angelic mastering: 27 dense IR measurements, 3 Mix levels, equal-log bands");
    // Current factory controls, old and new at identical settings. Preserve
    // broad-band power and decay/density; report narrow notches rather than
    // implying all-input phase immunity. A worse audible-band result blocks.
    const auto& factory=armix::builtin_fx::reverbSisFactoryPrograms.back();
    for(int fs:rates) {
        const auto old=measure(fs,factory.values[1],factory.values[3],6u);
        const auto now=measure(fs,factory.values[1],factory.values[3],7u);
        const double wetDb=10.*std::log10(now.wetEnergy/old.wetEnergy);
        const double sideDb=10.*std::log10(now.sideEnergy/old.sideEnergy);
        std::printf("COHERENT MASTER fs=%d wetDb=%.3f sideDb=%.3f p05Old=%.3f p05New=%.3f bandMinOld=%.3f bandMinNew=%.3f fineOld=%.3f fineNew=%.3f nedOld=%.4f nedNew=%.4f\n",
                    fs,wetDb,sideDb,old.minP05,now.minP05,old.minBand,now.minBand,old.minFine,now.minFine,old.density,now.density);
        check(std::abs(wetDb)<=1.&&std::abs(sideDb)<=.05,"Coherent preserves diffuse level");
        check(now.minBand>=old.minBand-.5&&now.minP05>=old.minP05-.5&&now.maxBand<=old.maxBand+.5,
              "Coherent bounded equal-log band coloration");
        check(now.density>=old.density-.08,"Coherent preserves echo density");
    }
    std::puts("PASS Coherent mastering: 6 dense matched IRs, 3 rates");
}
