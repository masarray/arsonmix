// SPDX-License-Identifier: AGPL-3.0-only
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../engine/builtin_fx/ReverbSisFactoryPrograms.h"
#include "../third_party/arsonverb/src/dsp/Primitives.hpp"
#include "../third_party/arsonverb/include/arverb/AlosisKaraoke.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
#include <cstdint>
#include <utility>

int main() {
    using namespace arverb;
    using armix::builtin_fx::alosisFactoryPrograms;
    // Direct audio checks, not just a graph of nominal control settings.
    {
        // A half-sample 12 kHz tap at 48 kHz must not lose the amount of
        // top end that the original first-order delay lost on every loop.
        detail::Delay delay;
        delay.prepare(128);
        double linear=0.,cubic=0.;
        for(int n=0;n<4096;++n){
            const float sample=static_cast<float>(std::cos(.5*3.141592653589793*n));
            delay.push(sample);
            const float l=delay.read(37.5f),c=delay.readLagrange(37.5f);
            assert(delay.read(37.f)==delay.readLagrange(37.f));
            if(n>128){linear+=double(l)*l;cubic+=double(c)*c;}
        }
        const auto air=10.*std::log10(cubic/linear);
        assert(air>1.8&&air<2.1);
        std::printf("12 kHz fractional read: %+.2f dB vs linear\n",air);
    }
    // Production stereo engine: subtract the identical plate (including automatic
    // predelay) to observe only the extra echo. The second tap must change sides.
    for(const double rate:{44100.,48000.,96000.,192000.}){
        for(const float bpm:{0.f,120.f}){
            const auto timing=alosisKaraokeTiming(2.f,bpm);
            assert(std::abs(timing.preMs-44.f)<.001f&&
                   std::abs(timing.echoMs-(bpm?375.f:440.f))<.001f);
            const auto tap=static_cast<std::size_t>(std::lround(rate*.001*timing.echoMs));
            const auto start=bpm>0.f?0u:static_cast<std::size_t>(rate*.10);
            const auto n=3*tap+start+2048;
            const auto run=[&](bool karaoke,bool dry,bool singing,int block){
                Engine e;
                const auto& p=alosisFactoryPrograms.back();
                assert(p.karaoke);
                for(std::size_t k=0;k<p.room.values.size();++k)
                    e.setParameter(static_cast<Parameter>(k),p.room.values[k]);
                e.setParameter(Parameter::PreDelayMs,timing.preMs);
                e.setAlosisSculpt(p.sculpt);
                e.setVoicing(alosisVoicingProfile);
                e.setAlosisKaraoke(karaoke,bpm);
                if(dry)e.setParameter(Parameter::Mix,0.f);
                e.prepare(rate,true);
                std::vector<float> in(n),l(n),r(n);
                in[start]=.35f;
                // Sustained vocal-like tone around first repeat (after impulse).
                // Its own echo occurs later and cannot enter the measured window.
                if(singing)for(auto j=start+tap-static_cast<std::size_t>(rate*.095);
                    j<start+tap+static_cast<std::size_t>(rate*.06);++j)
                    in[j]=.37f*std::sin(float(2.*detail::kPi*223.*j/rate));
                for(std::size_t j=0;j<n;j+=block)
                    e.process(in.data()+j,in.data()+j,l.data()+j,r.data()+j,std::min<std::size_t>(block,n-j));
                if(dry)assert(in==l&&in==r);
                for(std::size_t j=0;j<n;++j)assert(std::isfinite(l[j])&&std::isfinite(r[j]));
                return std::array{std::move(l),std::move(r)};
            };
            const auto plate=run(false,false,false,64);
            const auto echo=run(true,false,false,64);
            const auto alternate=run(true,false,false,257);
            assert(echo==alternate);
            run(true,true,false,64);
            const auto singer=run(true,false,true,64),singerPlate=run(false,false,true,64);
            std::array<double,2> first{},second{};
            double duringVocal=0.;
            for(int ch=0;ch<2;++ch){
                for(std::size_t j=0;j<start+tap-2;++j)assert(plate[ch][j]==echo[ch][j]);
                for(std::size_t j=0;j<static_cast<std::size_t>(rate*.002);++j){
                    const auto a=start+tap-1+j,b=start+2*tap-1+j;
                    const double d1=echo[ch][a]-plate[ch][a],d2=echo[ch][b]-plate[ch][b];
                    first[ch]+=d1*d1;second[ch]+=d2*d2;
                    const double sung=singer[ch][a]-singerPlate[ch][a];
                    duringVocal+=sung*sung;
                }
            }
            assert(first[0]>1.e-5&&first[0]>4.*first[1]);
            assert(second[1]>1.e-7&&second[1]>2.*second[0]);
            const auto duckDb=10.*std::log10(duringVocal/(first[0]+first[1]));
            assert(duckDb < -4.&&duckDb > -22.);
            std::printf("Karaoke %.0f Hz | %.0f ms | left/right repeats | %.1f dB echo duck\n",
                        rate,timing.echoMs,duckDb);
        }
    }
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
    const auto render=[](double rate,int preset,int period,bool dryOnly,bool sculpt=false,bool monoWet=false) {
        Engine e;
        const auto& factory=alosisFactoryPrograms[static_cast<std::size_t>(preset)];
        const auto& p=factory.room;
        assert(factory.sculpt.valid());
        e.setAlosisSculpt(factory.sculpt);
        for(std::size_t i=0;i<p.values.size();++i)
            e.setParameter(static_cast<Parameter>(i),i==amount&&dryOnly?0.f:
                monoWet&&i==static_cast<std::size_t>(Parameter::Width)?0.f:p.values[i]);
        e.setAlgorithm(static_cast<Algorithm>(p.algorithm));
        e.setVoicing(alosisVoicingProfile);
        if(sculpt){
            AlosisSculpt settings;
            settings.values[AlosisSculpt::body] = -3.f;
            settings.values[AlosisSculpt::air] = 2.f;
            settings.values[AlosisSculpt::output] = -2.f;
            settings.values[AlosisSculpt::frequency(2)] = 930.f;
            settings.values[AlosisSculpt::frequency(2)+1] = -8.f;
            e.setAlosisSculpt(settings);
        }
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
        if(dryOnly){assert(a==l&&b==r);return std::array{std::move(l),std::move(r)};}
        if(monoWet){
            for(std::size_t i=phrase;i<size;++i)assert(l[i]==r[i]);
            return std::array{std::move(l),std::move(r)};
        }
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
        return std::array{std::move(l),std::move(r)};
    };
    for(const double rate:{44100.,48000.,96000.,192000.}){
        render(rate,0,32,true);
        for(int i=0;i<static_cast<int>(alosisFactoryPrograms.size());++i)render(rate,i,128,false);
    }
    for(const double rate:{8000.,44100.,48000.,96000.,192000.}){
        // At its centre the bell must give its actual requested dB and introduce no delay line.
        AlosisWetSculpt wet;AlosisSculpt setting;
        const auto i=AlosisSculpt::frequency(2);
        setting.values[i]=500.f;setting.values[i+1]=-8.f;
        wet.set(setting,rate,true);
        double x=0,y=0;
        for(int n=0;n<int(rate*.25);++n){
            float l=.2f*std::sin(float(2.*3.141592653589793*500.*n/rate)), r=l;
            if(n>rate*.12)x+=double(l)*l;
            wet.process(l,r);
            assert(l==r&&std::isfinite(l));
            if(n>rate*.12)y+=double(l)*l;
        }
        assert(std::abs(10.*std::log10(y/x)+8.)<.15);
        // Live automation at supported extremes cannot destabilize the stereo filters.
        for(int n=0;n<int(rate*.16);++n){
            if(n%37==0){
                setting.values[i]=(n/37)%2?20.f:20000.f;
                setting.values[i+1]=(n/37)%2?-12.f:12.f;
                setting.values[i+2]=8.f;
                wet.set(setting,rate,false);
            }
            float l=.2f*std::sin(float(2.*3.141592653589793*500.*n/rate)),r=l;
            wet.process(l,r);assert(std::isfinite(l)&&l==r&&std::abs(l)<2.f);
        }
    }
    render(48000.,0,128,true,true);
    const auto shaped=render(48000.,0,128,false,true);
    const auto shortBlocks=render(48000.,0,32,false);
    const auto longBlocks=render(48000.,0,256,false);
    assert(shaped!=longBlocks);
    for(int c=0;c<2;++c)
        for(std::size_t i=0;i<shortBlocks[c].size();++i)
            assert(std::abs(shortBlocks[c][i]-longBlocks[c][i])<1.e-6f);
    render(48000.,15,128,false,false,true);

    // A/B the production return, not just nominal knob targets. A deterministic
    // phrase surrogate feeds the same tank in each pass. Capture the actual wet
    // contribution from the same tap as the native LCD.
    for(const int id:{0,5,6,7,8,9,10,11,12,13,14,15}) {
        constexpr int fs=48000, frames=fs*3, phraseEnd=fs*13/10;
        std::vector<float> input(frames);
        std::uint32_t rng=1;
        for(int i=0;i<phraseEnd;++i) {
            rng=rng*1664525u+1013904223u;
            const double t=double(i)/fs;
            const double env=.65+.35*std::cos(2.*detail::kPi*3.*t);
            input[i]=static_cast<float>(env*(.28*std::sin(2.*detail::kPi*193.*t)+
                .12*std::sin(2.*detail::kPi*386.*t)+.085*std::sin(2.*detail::kPi*1544.*t)+
                .11*(double(rng>>8)/8388608.-1.)));
        }
        const auto capture=[&](bool tone,bool duck,int program){
            Engine e;
            const auto& preset=alosisFactoryPrograms[static_cast<std::size_t>(program)];
            for(std::size_t i=0;i<preset.room.values.size();++i)
                e.setParameter(static_cast<Parameter>(i),
                    !duck&&i==static_cast<std::size_t>(Parameter::DuckAmount)?0.f:preset.room.values[i]);
            e.setAlgorithm(static_cast<Algorithm>(preset.room.algorithm));
            e.setVoicing(alosisVoicingProfile);
            AlosisSculpt sculpt;
            // Keep preset trim identical in both passes. Tone deltas are
            // not an artifact of the fader; return lift is tested separately.
            sculpt.values[AlosisSculpt::output]=preset.sculpt.values[AlosisSculpt::output];
            if(tone)sculpt=preset.sculpt;
            e.setAlosisSculpt(sculpt);
            e.prepare(fs,true);
            struct Tap { std::vector<float> left,right; int pos=0; }
                tap{std::vector<float>(frames),std::vector<float>(frames)};
            e.setAlosisWetTap(&tap,[](void* x,float l,float r) noexcept {
                auto& t=*static_cast<Tap*>(x);
                assert(t.pos<int(t.left.size()));t.left[t.pos]=l;t.right[t.pos++]=r;
            });
            std::array<float,128> l{},r{};
            for(int i=0;i<frames;i+=128)
                e.process(input.data()+i,input.data()+i,l.data(),r.data(),std::min(128,frames-i));
            assert(tap.pos==frames);
            return std::array{std::move(tap.left),std::move(tap.right)};
        };
        const auto tuned=capture(true,false,id), flat=capture(false,false,id), ducked=capture(true,true,id);
        const auto band=[](const auto& x,const auto& frequencies){
            double energy=0.;
            for(const auto f:frequencies){
                const auto angle=2.*3.141592653589793*f/fs;
                const auto cosw=std::cos(angle), sinw=std::sin(angle);
                const auto c=2.*cosw;
                double a=0.,b=0.;
                for(int n=fs/2;n<phraseEnd;++n){
                    const double phase=3.141592653589793*double(n-fs/2)/(phraseEnd-fs/2);
                    const double w=std::sin(phase);
                    const double next=x[n]*w*w+c*a-b;
                    b=a;a=next;
                }
                energy+=(a-b*cosw)*(a-b*cosw)+(b*sinw)*(b*sinw);
            }
            return energy;
        };
        const std::array body{180.,230.,270.};
        const std::array ring{420.,485.,1200.,1450.,1544.,1800.};
        const std::array air{8500.,9200.,10100.,11200.,12000.};
        const auto tilt=[&](const auto& hz){
            return 10.*std::log10((band(tuned[0],hz)+band(tuned[1],hz))/
                                  (band(flat[0],hz)+band(flat[1],hz)));
        };
        const auto relative=[&](int a,int b){
            double dry=0.,wet=0.;
            for(int c=0;c<2;++c)
                for(int i=a;i<b;++i){dry+=double(tuned[c][i])*tuned[c][i];wet+=double(ducked[c][i])*ducked[c][i];}
            return 10.*std::log10(wet/dry);
        };
        const auto sung=relative(fs/2,phraseEnd), release=relative(phraseEnd+fs*28/100,phraseEnd+fs*43/100);
        std::printf("voice proxy | %s | body %+.2f mid %+.2f air %+.2f | wet duck %+.2f recovered %+.2f dB\n",
                    alosisFactoryPrograms[static_cast<std::size_t>(id)].name,tilt(body),tilt(ring),tilt(air),sung,release);
        assert(tilt(body)>-1.3&&tilt(body)<2.6);
        assert(tilt(ring)<-1.4&&tilt(air)>0.5);
        assert(sung<-.3&&sung>-4.5&&std::abs(release)<.6);
        if(id>=12){
            // More than a cosmetic EQ retune: confirm audible return headroom
            // against the respective working preset, both with configured duck.
            constexpr std::array working{6,7,10,0};
            const auto ref=capture(true,true,working[static_cast<std::size_t>(id-12)]);
            const auto sum=[](const auto& x){
                double e=0.;
                for(const auto& channel:x)
                    for(int i=fs/2;i<phraseEnd+fs/2;++i)e+=double(channel[i])*channel[i];
                return e;
            };
            const auto lift=10.*std::log10(sum(ducked)/sum(ref));
            std::printf("audition lift | %s | %+.2f dB wet vs %s\n",
                alosisFactoryPrograms[static_cast<std::size_t>(id)].name,lift,
                alosisFactoryPrograms[static_cast<std::size_t>(working[static_cast<std::size_t>(id-12)])].name);
            assert(lift>1.5&&lift<9.);
        }
        if(id==15){
            // Protect the intended audible tail spectrum in *both* channels.
            // Measure stereo side relative to mid by frequency, not L/R gain.
            const auto relativeSide=[&](int from,int to){
                std::array<detail::LowPass,2> low{},high{};
                const auto lc=detail::lowPassCoeff(550.f,fs),hc=detail::lowPassCoeff(5200.f,fs);
                double energy[2][2]{};
                for(int i=0;i<to;++i){
                    const auto l=ducked[0][i],r=ducked[1][i];
                    const float v[]{.5f*(l+r),.5f*(l-r)};
                    for(int c=0;c<2;++c){
                        const auto body=low[c].process(v[c],lc);
                        const auto air=v[c]-high[c].process(v[c],hc);
                        if(i>=from){energy[c][0]+=double(body)*body;energy[c][1]+=double(air)*air;}
                    }
                }
                return std::array{10.*std::log10(energy[1][0]/energy[0][0]),
                                  10.*std::log10(energy[1][1]/energy[0][1])};
            };
            const auto side=relativeSide(phraseEnd+fs/10,phraseEnd+fs/2);
            std::printf("Sparkling Vocal tail: body S/M %.2f dB, air S/M %.2f dB\n",side[0],side[1]);
            assert(side[1]>side[0]+2.5&&side[1]>-3.&&side[1]<6.);
        }
    }
}
