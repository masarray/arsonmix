// SPDX-License-Identifier: AGPL-3.0-only
#include "dsp/Engine.h"
#include <cstdlib>
#include <iostream>
#include <memory>
#include <vector>
using namespace rappson;
using namespace rappson::dsp;
static void req(bool v,const char* why){if(!v){std::cerr<<"CONTINUITY_FAIL "<<why<<std::endl;std::exit(1);}}
int main(){
    for(double rate:{32000.,44100.,48000.,96000.,192000.}){
        VoiceContinuity seam;seam.prepare(rate);
        const auto n=static_cast<unsigned>(std::ceil(rate*.005));
        float prior=0;
        for(unsigned i=0;i<n;++i){
            const float out=seam.process(0.f,.5f,true,true,1.f,1.f);
            req(out>=prior&&out-prior<=.76f/static_cast<float>(rate*.002)+1.e-5f,"bounded acquisition");prior=out;
        }
        req(prior==.5f,"full wet reached");
        // Release supported grains, never hold a sample after support ends.
        for(unsigned i=0;i<n;++i){
            const float out=seam.process(0.f,.5f,true,false,1.f,1.f);
            req(out<=prior&&prior-out<=.76f/static_cast<float>(rate*.004)+1.e-5f,"bounded release");prior=out;
        }
        req(prior==0.f,"release to exact dry");
        for(unsigned i=0;i<n;++i)seam.process(0.f,.5f,true,true,1.f,1.f);
        req(seam.process(.13f,.5f,false,false,0.f,1.f)==.13f,"missing PCM never held");
        req(seam.process(-.13f,.5f,true,true,0.f,1.f)==-.13f,"zero coverage exact dry");
        TransientGuard guard;guard.prepare(rate);
        prior=1.f;float smallest=1.f;
        for(unsigned i=0;i<n;++i){
            const float x=i<8?0.f:((i&1u)?1.f:-1.f);
            const float g=guard.process(x);
            req(prior-g<=1.f/static_cast<float>(std::round(rate*.001))+1.e-6f,"sample-rate stable transient attack");
            smallest=std::min(smallest,g);prior=g;
        }
        req(smallest<.5f,"transient guard still engages");
    }
    // Actual engine with phase-continuous vowels, abrupt note changes,
    // unvoiced consonant and silence; no broad output limiter or added delay.
    constexpr double rate=48000.;
    std::vector<float> source(96000);double phase=0;std::uint32_t rng=23;
    for(std::size_t i=0;i<source.size();++i){
        const double t=i/rate;
        const double f=t<.5?112.:t<1.?225.:t<1.5?180.:335.;
        phase+=2.*pi*f*std::exp2(.18*std::sin(2.*pi*5.*t)/12.)/rate;
        rng=rng*1664525u+1013904223u;
        const float noise=static_cast<float>(static_cast<int>(rng>>16)-32768)/32768.f;
        const double local=std::fmod(t,.25);
        const float env=static_cast<float>(std::clamp(std::min(local,.25-local)*500.,0.,1.));
        source[i]=local<.020?0.f:local>.18?.04f*noise*env:env*static_cast<float>(.13*std::sin(phase)+.09*std::sin(2*phase)+.025*std::sin(3*phase));
    }
    for(auto quality:{Engine::QualityMode::legacy,Engine::QualityMode::advanced}){
        for(auto mode:{Engine::LatencyMode::balanced32,Engine::LatencyMode::live20,Engine::LatencyMode::fast12,Engine::LatencyMode::creative48}){
            PreviewPort p;p.write(Param::fxOn,0);p.write(Param::play,0);p.write(Param::scale,2);p.write(Param::input,3);p.write(Param::humanize,0);p.write(Param::retune,3);
            const auto render=[&](unsigned block,bool tune){
                auto engine=std::make_unique<Engine>();req(engine->prepare(rate,mode,quality),"prepare");
                p.write(Param::tune,tune?1.f:0.f);engine->setParameters(p.capture());
                auto y=source;y.resize(source.size()+engine->latencySamples(),0.f);
                for(std::size_t i=0;i<y.size();i+=block)engine->processPrepared(y.data()+i,nullptr,static_cast<int>(std::min<std::size_t>(block,y.size()-i)));
                for(float s:y)req(std::isfinite(s)&&std::abs(s)<=8.f,"finite PCM");
                if(!tune)for(std::size_t i=0;i<y.size();++i)req(y[i]==(i<engine->latencySamples()?0.f:source[i-engine->latencySamples()]),"neutral path exact");
                return y;
            };
            const auto a=render(64,true),b=render(257,true),dry=render(127,false);
            req(a==b,"block partition exact");req(a!=dry,"actual pitch correction");
            double peak=0,curvature=0,power=0;
            for(std::size_t i=2;i<a.size();++i){
                peak=std::max(peak,static_cast<double>(std::abs(a[i]-a[i-1])));
                const double d=a[i]-2.*a[i-1]+a[i-2];curvature+=d*d;power+=a[i]*a[i];
            }
            std::cout<<"CONTINUITY_PHRASE quality="<<static_cast<int>(quality)<<" mode="<<static_cast<int>(mode)<<" peak_delta="<<peak<<" normalized_second_difference="<<std::sqrt(curvature/std::max(power,1.e-20))<<std::endl;
        }
    }
    std::cout<<"RAPPSON_CONTINUITY_PASS"<<std::endl;
}
