// SPDX-License-Identifier: AGPL-3.0-only
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../engine/builtin_fx/ReverbSisFactoryPrograms.h"
#include "../third_party/arsonverb/src/dsp/Primitives.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

int main() {
    using namespace arverb;
    using armix::builtin_fx::alosisFactoryPrograms;
    // Direct audio checks, not just a graph of nominal control settings.
    for(const float rate:{44100.f,48000.f,96000.f,192000.f}) {
        const auto attenuation=[rate](float freq) {
            detail::PostSumSilkGuard guard;
            guard.prepare(rate);
            double before=0.,after=0.;
            for(int n=0;n<static_cast<int>(rate*.30f);++n){
                float l=.20f*std::sin(2.f*detail::kPi*freq*static_cast<float>(n)/rate),r=l;
                if(n>rate*.15f)before+=double(l)*l;
                guard.process(l,r,.82f,1.f);
                assert(l==r);
                if(n>rate*.15f)after+=double(l)*l;
            }
            return 10.*std::log10(after/before);
        };
        const auto ess=attenuation(7300.f),air=attenuation(12000.f);
        assert(ess < -3. && air > -1.);
        detail::AlosisHarmonicColour tint;tint.prepare(rate);
        constexpr double source=1700.;
        double h2=0.,dc=0.;int samples=0;
        for(int n=0;n<static_cast<int>(rate*.30f);++n){
            const double w=2.*3.141592653589793*source*n/rate;
            const float dry=static_cast<float>(.20*std::sin(w));
            const float wet=tint.process(dry,0);
            assert(tint.process(0.f,1)==0.f);
            if(n>=static_cast<int>(rate*.15f)){
                h2+=(wet-dry)*std::cos(2.*w);dc+=wet-dry;++samples;
            }
        }
        const auto h2DB=20.*std::log10(std::abs(h2)*2./(.20*samples));
        assert(h2DB>-100.&&h2DB< -45.&&std::abs(dc/samples)<1.e-6);
        std::printf("%g Hz: controlled S attenuation %.2f dB, air %.2f dB, H2 projection %.2f dBc\n",rate,ess,air,h2DB);
    }
    constexpr std::size_t amount=static_cast<std::size_t>(Parameter::Mix);
    const auto render=[](double rate,int preset,int period,bool dryOnly) {
        Engine e;
        const auto& p=alosisFactoryPrograms[static_cast<std::size_t>(preset)];
        for(std::size_t i=0;i<p.values.size();++i)
            e.setParameter(static_cast<Parameter>(i),i==amount&&dryOnly?0.f:p.values[i]);
        e.setAlgorithm(static_cast<Algorithm>(p.algorithm));
        e.setVoicing(alosisVoicingProfile);
        e.prepare(rate,true);
        const std::size_t size=static_cast<std::size_t>(rate*4.);
        const std::size_t phrase=static_cast<std::size_t>(rate*.46);
        const std::size_t predelay=static_cast<std::size_t>(rate*p.values[1]/1000.)-2;
        std::vector<float> a(size),b(size),l(size),r(size);
        for(std::size_t i=0;i<phrase;++i){
            const double t=static_cast<double>(i)/rate;
            const double shape=(1.+std::sin(21.*t))*.5;
            a[i]=static_cast<float>((std::sin(930.*t)+.45*std::sin(2790.*t)+.25*std::sin(5100.*t))*.18*shape);
            b[i]=a[i];
        }
        a[0]=.5f;b[0]=-.25f;
        for(std::size_t i=0;i<size;i+=static_cast<std::size_t>(period))
            e.process(a.data()+i,b.data()+i,l.data()+i,r.data()+i,
                std::min(static_cast<std::size_t>(period),size-i));
        if(dryOnly){assert(a==l&&b==r);return l;}
        double tail=0.,stereo=0.,end=0.;float peak=0.f;
        for(std::size_t i=0;i<size;++i) {
            assert(std::isfinite(l[i])&&std::isfinite(r[i]));
            peak=std::max(peak,std::max(std::abs(l[i]),std::abs(r[i])));
            if(i<predelay)assert(l[i]==a[i]&&r[i]==b[i]);
            if(i>phrase&&i<phrase+static_cast<std::size_t>(rate*.75)){
                tail+=double(l[i])*l[i]+double(r[i])*r[i];
                stereo+=std::abs(l[i]-r[i]);
            }
            if(i>size-static_cast<std::size_t>(rate*.4))
                end+=double(l[i])*l[i]+double(r[i])*r[i];
        }
        assert(peak<.75f&&tail>1.e-7&&stereo>.001&&end<tail*.01);
        std::printf("%g Hz preset=%d block=%d peak=%.5f tailEnergy=%.6f remaining=%.9f\n",
                    rate,preset,period,peak,tail,end);
        return l;
    };
    for(const double rate:{44100.,48000.,96000.,192000.}){
        render(rate,0,32,true);
        for(int i=0;i<static_cast<int>(alosisFactoryPrograms.size());++i)render(rate,i,128,false);
    }
    const auto shortBlocks=render(48000.,0,32,false);
    const auto longBlocks=render(48000.,0,256,false);
    for(std::size_t i=0;i<shortBlocks.size();++i)
        assert(std::abs(shortBlocks[i]-longBlocks[i])<1.e-6f);
}
