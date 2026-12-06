// P5: user-reported disappearing Mix and airless wet signal.
// Numerical gates: dry onset, 50% constant-power law, wet existence,
// mono fold, controlled shelf frequency selectivity and sweep continuity.
// Sound quality still needs real user listening and host validation.
#include <arverb/Reverb.hpp>
#include "../src/dsp/Primitives.hpp"
#include "../../../engine/builtin_fx/ReverbSisFactoryPrograms.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

static void check(bool ok,const char* why) {
    if (!ok) {std::fprintf(stderr,"MIX/AIR FAILURE: %s\n",why);std::abort();}
}
static double shelfGain(float hz,float air,float fs) {
    arverb::detail::AirShelf shelf;
    const float coefficient=arverb::detail::lowPassCoeff(7800.0f,fs);
    double before=0,after=0;
    for(int i=0;i<48000;++i) {
        float s=0.3f*std::sin(2.0f*arverb::detail::kPi*hz*i/fs);
        float out=shelf.process(s,coefficient,air);
        if(i>24000) {before+=s*s;after+=out*out;}
    }
    return std::sqrt(after/before);
}
static double render(int mode,float mix,bool mono,bool musical=false,float duck=0.f,
                     bool broadband=false,float width=-1.f) {
    arverb::Engine e;
    e.loadPreset(arverb::Preset::VocalPlate);
    e.setAlgorithm(static_cast<arverb::Algorithm>(mode));
    e.setParameter(arverb::Parameter::Mix,mix);
    e.setParameter(arverb::Parameter::DuckAmount,duck);
    if(width>=0.f) e.setParameter(arverb::Parameter::Width,width);
    e.prepare(48000.0,musical);
    std::array<float,128> l{},r{},a{},b{};
    double sum=0.0;
    for(int block=0;block<600;++block) {
        for(int i=0;i<128;++i) {
            float t=static_cast<float>(block*128+i);
            l[i]=0.25f*std::sin(t*0.061f)+0.09f*std::sin(t*0.72f);
            if(broadband) {
                // Deterministic harmonic-rich voiced proxy; not a human
                // listening test, and no external/licensed audio fixture.
                float voice=0.f;
                for(int h=1;h<=24;++h)
                    voice+=(0.23f/static_cast<float>(h))*
                        std::sin(t*0.0242f*h + 0.37f*h*h);
                l[i]=voice;
            }
            r[i]=mono?l[i]:0.22f*std::sin(t*0.041f+0.7f);
        }
        e.process(l.data(),r.data(),a.data(),b.data(),128);
        for(int i=0;i<128;++i) {
            check(std::isfinite(a[i])&&std::isfinite(b[i]),"finite all mixes/modes");
            if(block>200) {
                const float collapsed=0.5f*(a[i]+b[i]);
                sum+=static_cast<double>(collapsed)*collapsed;
            }
        }
    }
    return std::sqrt(sum/(399.0*128.0));
}
// P8 real-engine tone probes: gate the final wet spectrum, not only a
// disconnected shelf primitive. Measurements are RMS, not listening scores.
static double wetTone(int mode, float hz, float highCut,
                      bool musical=false,bool matchTone=false) {
    arverb::Engine e;
    e.setAlgorithm(static_cast<arverb::Algorithm>(mode));
    e.setParameter(arverb::Parameter::Mix, 1.0f);
    e.setParameter(arverb::Parameter::PreDelayMs, 0.0f);
    e.setParameter(arverb::Parameter::DecaySeconds, 2.3f);
    e.setParameter(arverb::Parameter::DampingHz, 16500.0f);
    e.setParameter(arverb::Parameter::HighCutHz, highCut);
    e.setParameter(arverb::Parameter::DuckAmount, 0.0f);
    e.setParameter(arverb::Parameter::ModDepthMs, 0.0f);
    if(matchTone) {
        const float coeff=arverb::detail::musicalWetLowCutCoeff(150.f,48000.f);
        const float equivalent=-std::log1p(-coeff)*48000.f/(2.f*arverb::detail::kPi);
        e.setParameter(arverb::Parameter::LowCutHz,musical?150.f:equivalent);
        e.setParameter(arverb::Parameter::Diffusion,.62f);
    }
    e.prepare(48000.0,musical);
    std::array<float,128> l{},r{},a{},b{};
    double energy=0.0;
    for(int block=0;block<360;++block) {
        for(int j=0;j<128;++j) {
            const float phase=2.0f*arverb::detail::kPi*hz*
                static_cast<float>(block*128+j)/48000.0f;
            l[j]=r[j]=0.18f*std::sin(phase);
        }
        e.process(l.data(),r.data(),a.data(),b.data(),128);
        if (block>=160) for(int j=0;j<128;++j)
            energy+=static_cast<double>(a[j])*a[j]+static_cast<double>(b[j])*b[j];
    }
    return std::sqrt(energy/(200.0*128.0*2.0));
}

// Independent complex magnitude formula for the real HP primitive.
// A pair of equal stages has amplitude equal to the single-stage power.
static double cascadeAmplitude(double coeff,double hz,double fs) {
    const double pole=1.0-coeff;
    const double s=std::sin(3.14159265358979323846*hz/fs);
    const double d=4.0*s*s;
    return pole*pole*d/(coeff*coeff+pole*d);
}
static double bodyTone(int mode,double fs,float cutoff,bool musical) {
    arverb::Engine engine;
    engine.loadPreset(arverb::Preset::VocalPlate);
    engine.setAlgorithm(static_cast<arverb::Algorithm>(mode));
    engine.setParameter(arverb::Parameter::LowCutHz,cutoff);
    // Isolate filter transfer: at <=.62 both profiles use identical
    // diffusion/injection; high-density texture has its own PCM test.
    engine.setParameter(arverb::Parameter::Diffusion,.62f);
    engine.setParameter(arverb::Parameter::HighCutHz,5500.f); // isolate HP knee, no air shelf
    engine.setParameter(arverb::Parameter::Mix,1.f);
    engine.setParameter(arverb::Parameter::DuckAmount,0.f);
    engine.setParameter(arverb::Parameter::ModDepthMs,0.f);
    engine.prepare(fs,musical);
    std::array<float,128> l{},r{},a{},b{};
    const int blocks=static_cast<int>(3.0*fs/128);
    double energy=0.0;
    for(int block=0;block<blocks;++block) {
        for(int j=0;j<128;++j)
            l[j]=r[j]=static_cast<float>(.12*std::sin(
                6.283185307179586*cutoff*(block*128+j)/fs));
        engine.process(l.data(),r.data(),a.data(),b.data(),128);
        if(block>=blocks*2/3) for(int j=0;j<128;++j) {
            check(std::isfinite(a[j])&&std::isfinite(b[j]),"finite body tone");
            energy+=double(a[j])*a[j]+double(b[j])*b[j];
        }
    }
    return std::sqrt(energy/(2.0*128*(blocks-blocks*2/3)));
}
// Compare two identical musical tanks with only Duck changed. The
// reference runs in parallel, so decay and modulation cannot masquerade
// as recovery. Voice-presence excitation ends at 1.2s; measure the same
// wet tail during the pause, not a normalized synthetic gain envelope.
static void phraseDucking(double fs,int mode) {
    arverb::Engine raw, duck;
    for(auto* e:{&raw,&duck}) {
        e->loadPreset(arverb::Preset::VocalPlateClean);
        e->setAlgorithm(static_cast<arverb::Algorithm>(mode));
        e->setParameter(arverb::Parameter::Mix,1.f);
        e->setParameter(arverb::Parameter::DecaySeconds,3.f);
        e->setParameter(arverb::Parameter::DuckAmount,e==&raw?0.f:1.f);
        e->prepare(fs,true);
    }
    constexpr int n=128;
    std::array<float,n> l{},r{},a{},b{},c{},d{};
    double rawActive=0,duckActive=0,rawGap=0,duckGap=0;
    const int blocks=static_cast<int>(fs*1.9/n);
    for(int block=0;block<blocks;++block) {
        for(int i=0;i<n;++i) {
            const double time=(block*n+i)/fs;
            const double gate=std::clamp((1.2-time)*100.0,0.0,1.0);
            l[i]=r[i]=static_cast<float>(gate*(.28*std::sin(6.283185307179586*2500*time)
                +.10*std::sin(6.283185307179586*180*time)));
        }
        raw.process(l.data(),r.data(),a.data(),b.data(),n);
        duck.process(l.data(),r.data(),c.data(),d.data(),n);
        for(int i=0;i<n;++i) {
            const double time=(block*n+i)/fs;
            check(std::isfinite(c[i])&&std::isfinite(d[i]),"finite dynamic wet");
            const double x=double(a[i])*a[i]+double(b[i])*b[i];
            const double y=double(c[i])*c[i]+double(d[i])*d[i];
            if(time>.7&&time<1.15){rawActive+=x;duckActive+=y;}
            if(time>1.65&&time<1.85){rawGap+=x;duckGap+=y;}
        }
    }
    check(rawActive>1.e-6&&rawGap>1.e-8,"reference phrase and tail measurable");
    const double active=std::sqrt(duckActive/rawActive),gap=std::sqrt(duckGap/rawGap);
    std::printf("Reverb-Sis dynamics fs=%.0f mode=%d active=%.3f gap=%.3f\n",fs,mode,active,gap);
    check(active>.35&&active<.90,"full Duck creates clearance without erasing wet");
    check(gap>.90&&gap<1.05&&gap>active+.08,"tail blooms back after phrase");
}

// Direct test of the existing wet shaper, with constant detector source
// and independent wet probes: selective presence vs body preservation.
static double selectiveGain(float fs,float frequency,bool musical) {
    arverb::detail::PresenceDucker shaper;
    shaper.prepare(fs,musical);
    double input=0,output=0;
    for(int i=0;i<static_cast<int>(fs*.6f);++i) {
        const float dry=.35f*std::sin(2.0f*arverb::detail::kPi*2500.f*i/fs);
        const float tone=.2f*std::sin(2.0f*arverb::detail::kPi*frequency*i/fs);
        float l=tone,r=tone;
        shaper.process(dry,dry,l,r,musical?1.5f:.6f);
        check(l==r&&std::isfinite(l),"selective stereo linked");
        if(i>fs*.3f){input+=double(tone)*tone;output+=double(l)*l;}
    }
    return std::sqrt(output/input);
}
static double albumToneGain(float fs,float frequency,float detector,float duck,float signature=0.f) {
    arverb::detail::AlbumLateTone tone;tone.prepare(fs);
    double input=0,output=0;
    for(int i=0;i<int(fs*.5f);++i) {
        const float x=.2f*std::sin(2.f*arverb::detail::kPi*frequency*i/fs);
        const float dry=.5f*std::sin(2.f*arverb::detail::kPi*detector*i/fs);
        float l=x,r=x;tone.process(dry,-dry,l,r,duck,1.f,signature);
        check(std::isfinite(l)&&l==r,"Album linked tone finite");
        if(i>fs*.25f){input+=double(x)*x;output+=double(l)*l;}
    }
    return std::sqrt(output/input);
}
static void albumEngineProbe(double fs,int mode) {
    arverb::Engine e;e.loadPreset(arverb::Preset::VocalPlateClean);
    e.setAlgorithm(static_cast<arverb::Algorithm>(mode));
    e.setAlbumReady(true);e.setParameter(arverb::Parameter::Mix,0.f);e.prepare(fs,true);
    std::array<float,128> l{},r{},a{},b{};
    for(int block=0;block<800;++block) {
        if(block==20)e.setParameter(arverb::Parameter::Mix,1.f);
        if(block==180)e.setAlbumReady(false);
        if(block==210)e.setAlbumReady(true);
        if(block==250)e.setVoicing(2);
        if(block==380)e.setVoicing(1);
        if(block==410)e.setVoicing(2);
        for(int i=0;i<128;++i) {
            const double t=(block*128+i)/fs;
            l[i]=r[i]=block<350?float(.16*std::sin(691.15*t)+.06*std::sin(16022.1*t)):0.f;
        }
        e.process(l.data(),r.data(),a.data(),b.data(),128);
        for(int i=0;i<128;++i) {
            check(std::isfinite(a[i])&&std::isfinite(b[i])&&std::abs(a[i])<2.f&&std::abs(b[i])<2.f,
                  "Album live profile morph bounded");
            if(block<20)check(std::abs(a[i]-l[i])<1.e-6f&&std::abs(b[i]-r[i])<1.e-6f,"Album dry endpoint");
        }
    }
}
// Retargeting mid-morph must be equivalent to letting the original
// morph finish and then applying only the latest request. A 1-frame host
// makes the transition endpoint independently observable. Compare full PCM,
// not just bounded peaks (a click may be finite and still audible).
static void signatureRetargetProbe(int fs,unsigned initial) {
    using P=arverb::Parameter;
    arverb::Engine burst,serial;
    for(auto* e:{&burst,&serial}) {
        e->loadPreset(arverb::Preset::VocalPlateClean);
        e->setAlgorithm(static_cast<arverb::Algorithm>(initial));
        e->setVoicing(2);
        e->setParameter(P::Mix,.65f);
        e->prepare(fs,true);
    }
    const unsigned first=(initial+1)%4,discarded=(initial+2)%4,last=(initial+3)%4;
    const float step=1.f/std::max(1.f,float(fs)*.100f);
    float blend=0.f;
    int duration=0;
    while(blend<1.f){blend=std::min(1.f,blend+step);++duration;}
    const int start=fs/5;
    double signalEnergy=0.;
    for(int i=0;i<start+2*duration+fs/20;++i) {
        if(i==start)for(auto* e:{&burst,&serial})e->setAlgorithm(static_cast<arverb::Algorithm>(first));
        if(i==start+duration/4)burst.setAlgorithm(static_cast<arverb::Algorithm>(discarded));
        if(i==start+duration/2)burst.setAlgorithm(static_cast<arverb::Algorithm>(last));
        if(i==start+duration)serial.setAlgorithm(static_cast<arverb::Algorithm>(last));
        const float l=float(.22*std::sin(2.*3.141592653589793*233.*i/fs)+.09*std::sin(2.*3.141592653589793*1700.*i/fs));
        const float r=float(.18*std::sin(2.*3.141592653589793*311.*i/fs));
        float a,b,c,d;
        burst.process(&l,&r,&a,&b,1);serial.process(&l,&r,&c,&d,1);
        check(std::isfinite(a)&&std::isfinite(b)&&a==c&&b==d,
              "Signature interrupted matrix morph equals serialized latest-target reference");
        signalEnergy+=double(a)*a+double(b)*b;
    }
    check(signalEnergy>1.,"Signature retarget exercised non-silent PCM");
}
static void vocalAnchorQualification() {
    using P=arverb::Parameter;
    using namespace armix::builtin_fx;
    constexpr int n=128;
    for(int fs:{44100,48000,96000})for(std::size_t program=0;program<reverbSisFactoryPrograms.size();++program) {
        const auto& preset=reverbSisFactoryPrograms[program];
        for(std::size_t i=0;i<preset.values.size();++i) {
            const auto& info=arverb::parameterInfo(static_cast<P>(i));
            check(preset.values[i]>=info.minimum&&preset.values[i]<=info.maximum,"valid factory program");
        }
        check(preset.values[0]<=.28f&&preset.values[10]<=1.20f,"intentional factory mix and width bounds");
        for(float mix:{0.f,.25f,.35f,.50f,.75f,1.f}) {
            arverb::Engine old,anchor;
            for(auto* e:{&old,&anchor}) {
                for(std::size_t i=0;i<preset.values.size();++i)e->setParameter(static_cast<P>(i),preset.values[i]);
                e->setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));
                e->setParameter(P::Mix,mix);
                e->setVoicing(e==&old?2u:3u);e->prepare(fs,true);
            }
            const double expected=1.-double(mix)*mix*mix-std::cos(1.5707963267948966*mix);
            std::array<float,n> l{},r{},a{},b{},c{},d{};
            double inEnergy=0.,oldEnergy=0.,newEnergy=0.,wetEnergy=0.;
            float peak=0.f;
            const int blocks=fs/n;
            for(int block=0;block<blocks;++block) {
                for(int i=0;i<n;++i) {
                    const double t=double(block*n+i)/fs;
                    const double env=.65+.35*std::sin(6.283185307179586*3.*t);
                    l[i]=r[i]=float(env*(.18*std::sin(6.283185307179586*173.*t)+.07*std::sin(6.283185307179586*519.*t)+.035*std::sin(6.283185307179586*1903.*t)));
                }
                old.process(l.data(),r.data(),a.data(),b.data(),n);
                anchor.process(l.data(),r.data(),c.data(),d.data(),n);
                for(int i=0;i<n;++i) {
                    check(std::isfinite(c[i])&&std::isfinite(d[i]),"Anchor finite");
                    check(std::abs((c[i]-a[i])-expected*l[i])<2.e-6&&std::abs((d[i]-b[i])-expected*r[i])<2.e-6,"Anchor difference is direct only");
                    if(mix==0.f||mix==1.f)check(a[i]==c[i]&&b[i]==d[i],"Anchor exact endpoint PCM");
                    peak=std::max(peak,std::max(std::abs(c[i]),std::abs(d[i])));
                    if(block>blocks/2) {
                        const double x=l[i],y=.5*(a[i]+b[i]),z=.5*(c[i]+d[i]);
                        inEnergy+=x*x;oldEnergy+=y*y;newEnergy+=z*z;
                        const double wet=z-(1.-double(mix)*mix*mix)*x;wetEnergy+=wet*wet;
                    }
                }
            }
            check(peak<1.f,"Anchor nominal voiced proxy headroom");
            if(mix>.25f&&mix<.76f)check(newEnergy>oldEnergy,"Anchor improves measured mono voiced energy");
            if(mix==1.f)check(wetEnergy>1.e-8,"factory pure wet is not silent");
            if(fs==48000&&mix==.5f)std::printf("Anchor factory %zu mix50 oldRMS=%.4f newRMS=%.4f peak=%.4f\n",program,std::sqrt(oldEnergy/inEnergy),std::sqrt(newEnergy/inEnergy),peak);
        }
    }
    // Profile changes at unchanged Mix must still update target with 25ms
    // smoothing; use long predelay to independently observe dry-only onset.
    arverb::Engine e;e.setVoicing(2);e.setParameter(P::Mix,.5f);
    e.setParameter(P::PreDelayMs,250.f);e.prepare(48000.,true);
    float in=.2f,l=0,r=0;e.process(&in,&in,&l,&r,1);
    const float before=l;e.setVoicing(3);e.process(&in,&in,&l,&r,1);
    check(l>before&&l-before<.001f,"Anchor recall is smoothed at unchanged Mix");
    for(int i=0;i<8000;++i)e.process(&in,&in,&l,&r,1);
    check(std::abs(l-.175f)<.0001f,"Anchor recall reaches new dry target");
    std::puts("PASS Vocal Anchor: 342 factory/rate/mix PCM cases, exact wet endpoints, smoothed profile recall");
}
// Full actual wet PCM, not just a detached EQ response. Compare identical
// factory values, same tank and input, including early reflections.
static void studioFinishQualification() {
    using P=arverb::Parameter;
    using namespace armix::builtin_fx;
    constexpr int n=128;
    for(int fs:{44100,48000,96000})for(std::size_t program=0;program<reverbSisFactoryPrograms.size();++program) {
        const auto& preset=reverbSisFactoryPrograms[program];
        // All 16 actual presets at 48k; four representative sources at other rates.
        if(fs!=48000&&program!=0&&program!=4&&program!=7&&program!=8)continue;
        for(float hz:{180.f,400.f,950.f,2500.f,9000.f}) {
            arverb::Engine old,finish;
            for(auto* e:{&old,&finish}) {
                for(std::size_t i=0;i<preset.values.size();++i)e->setParameter(static_cast<P>(i),preset.values[i]);
                e->setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));
                e->setParameter(P::Mix,1.f);
                e->setVoicing(e==&old?3u:4u);e->prepare(fs,true);
            }
            std::array<float,n> l{},r{},a{},b{},c{},d{};
            double before=0.,after=0.,fold=0.;
            const int blocks=int(1.5*fs/n);
            for(int block=0;block<blocks;++block) {
                for(int i=0;i<n;++i)l[i]=r[i]=float(.18*std::sin(6.283185307179586*hz*(block*n+i)/fs));
                old.process(l.data(),r.data(),a.data(),b.data(),n);
                finish.process(l.data(),r.data(),c.data(),d.data(),n);
                for(int i=0;i<n;++i) {
                    check(std::isfinite(c[i])&&std::isfinite(d[i])&&std::abs(c[i])<2.f&&std::abs(d[i])<2.f,"Studio Finish bounded PCM");
                    if(block>blocks*2/3) {
                        before+=double(a[i])*a[i]+double(b[i])*b[i];
                        after+=double(c[i])*c[i]+double(d[i])*d[i];
                        const double m=.5*(c[i]+d[i]);fold+=m*m;
                    }
                }
            }
            check(before>1.e-9&&after>1.e-9&&fold>1.e-10,"Studio Finish wet stereo and mono measurable");
            const double db=10.*std::log10(after/before);
            if(hz==180.f)check(db>.35&&db<1.5,"Studio Finish body lift");
            if(hz==950.f)check(db<-1.0&&db>-2.4,"Studio Finish nasal mid relief");
            if(hz==9000.f)check(std::abs(db)<.35,"Studio Finish air is not overboosted");
            std::printf("Studio Finish program=%zu rate=%d hz=%.0f deltaDb=%.3f\n",program,fs,hz,db);
        }
    }
    // Dry endpoint remains exactly the previous Anchor at every sample.
    arverb::Engine old,finish;
    for(auto* e:{&old,&finish}) {
        e->setParameter(P::Mix,0.f);e->setVoicing(e==&old?3u:4u);e->prepare(48000.,true);
    }
    for(int i=0;i<48000;++i) {
        const float x=.3f*std::sin(i*.037f);float a,b,c,d;
        old.process(&x,&x,&a,&b,1);finish.process(&x,&x,&c,&d,1);
        check(a==c&&b==d,"Studio Finish exact dry endpoint");
    }
    std::puts("PASS Studio Finish: 135 actual factory/rate/wet band PCM cases and dry endpoint");
}
// Test the real complete DSP at fixed settings, not synthetic tap math.
static void singerFeelQualification() {
    using P=arverb::Parameter;
    using namespace armix::builtin_fx;
    constexpr int n=128;
    for(int fs:{44100,48000,96000})for(int program:{16,17,18}) {
        const auto& preset=reverbSisFactoryPrograms[program];
        // Deliberately long predelay exposes independent early reflection.
        for(float predelay:{60.f,150.f}) {
            arverb::Engine studio,singer;
            for(auto* e:{&studio,&singer}) {
                for(std::size_t i=0;i<preset.values.size();++i)e->setParameter(static_cast<P>(i),preset.values[i]);
                e->setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));
                e->setParameter(P::Mix,1.f);e->setParameter(P::PreDelayMs,predelay);
                e->setVoicing(e==&studio?4u:5u);e->prepare(fs,true);
            }
            double earlyOld=0.,earlyNew=0.,mono=0.,total=0.;
            int onset=-1;
            for(int i=0;i<fs/3;++i) {
                float x=i==0?.5f:0.f,a,b,c,d;
                studio.process(&x,&x,&a,&b,1);singer.process(&x,&x,&c,&d,1);
                check(std::isfinite(c)&&std::isfinite(d),"Singer impulse finite");
                if(onset<0&&std::max(std::abs(c),std::abs(d))>1.e-6f)onset=i;
                if(i<fs*0.025) {
                    earlyOld+=double(a)*a+double(b)*b;earlyNew+=double(c)*c+double(d)*d;
                    mono+=.25*double(c+d)*(c+d);
                }
                total+=double(c)*c+double(d)*d;
            }
            check(onset>=int(fs*.007)&&onset<=int(fs*.008),"Singer onset 7-8ms independent of predelay");
            check(earlyOld<1.e-12&&earlyNew>1.e-6&&mono>.15*earlyNew,"Singer early support and mono energy");
            check(total>earlyNew,"Singer retains late space");
            std::printf("Singer Feel onset program=%d rate=%d predelay=%.0f onsetMs=%.3f earlyEnergy=%.8f\n",program,fs,predelay,1000.*onset/fs,earlyNew);
        }
        // Disable all early output to isolate adaptive tail attenuation.
        // Same input, same tank and same complete-wet filters. Duck=0
        // must preserve exact tail; Duck>0 reduces active-phrase energy.
        for(float duck:{0.f,.75f}) {
            arverb::Engine studio,singer;
            for(auto* e:{&studio,&singer}) {
                for(std::size_t i=0;i<preset.values.size();++i)e->setParameter(static_cast<P>(i),preset.values[i]);
                e->setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));
                e->setParameter(P::Mix,1.f);e->setParameter(P::EarlyLevel,0.f);
                e->setParameter(P::DuckAmount,duck);
                e->setVoicing(e==&studio?4u:5u);e->prepare(fs,true);
            }
            std::array<float,n> x{},a{},b{},c{},d{};
            double oldActive=0.,newActive=0.,oldGap=0.,newGap=0.;
            for(int block=0;block<3*fs/n;++block) {
                for(int i=0;i<n;++i) {
                    const int t=block*n+i;
                    x[i]=t<2*fs?float(.25*std::sin(6.283185307179586*173.*t/fs)+.09*std::sin(6.283185307179586*519.*t/fs)):0.f;
                }
                studio.process(x.data(),x.data(),a.data(),b.data(),n);
                singer.process(x.data(),x.data(),c.data(),d.data(),n);
                for(int i=0;i<n;++i) {
                    check(std::isfinite(c[i])&&std::isfinite(d[i]),"Singer phrase finite");
                    if(duck==0.f)check(std::abs(a[i]-c[i])<2.e-6f&&std::abs(b[i]-d[i])<2.e-6f,"Singer Duck/Early off tail unchanged");
                    const int t=block*n+i;
                    if(t>fs&&t<2*fs) {oldActive+=double(a[i])*a[i]+double(b[i])*b[i];newActive+=double(c[i])*c[i]+double(d[i])*d[i];}
                    if(t>int(2.55*fs)&&t<int(2.85*fs)) {oldGap+=double(a[i])*a[i]+double(b[i])*b[i];newGap+=double(c[i])*c[i]+double(d[i])*d[i];}
                }
            }
            if(duck>0.f) {
                check(oldActive>1.e-8&&oldGap>1.e-12,"Singer measurable tail");
                const double activeDb=10.*std::log10(newActive/oldActive),gapDb=10.*std::log10(newGap/oldGap);
                check(activeDb<-2.5&&activeDb>-8.f,"Singer active tail reduction");
                check(gapDb>activeDb+1.5,"Singer natural phrase bloom");
                std::printf("Singer Feel phrase program=%d rate=%d activeDb=%.3f gapDb=%.3f\n",program,fs,activeDb,gapDb);
            }
        }
        // Mix=0 must preserve exact dry samples.
        arverb::Engine studio,singer;
        for(auto* e:{&studio,&singer}) {e->setParameter(P::Mix,0.f);e->setVoicing(e==&studio?4u:5u);e->prepare(fs,true);}
        for(int i=0;i<fs/10;++i) {float x=.2f*std::sin(i*.043f),a,b,c,d;studio.process(&x,&x,&a,&b,1);singer.process(&x,&x,&c,&d,1);check(a==c&&b==d,"Singer zero dry latency");}
    }
    std::puts("PASS Singer Feel: 18 independent-onset, 18 phrase/duck, 9 exact dry cases");
}
// Performance qualification uses the real insert profile and in-place PCM
// path used by VocalReverbProcessor, rather than isolated wet-only filters.
// These are deterministic test signals, not singer listening or a limiter.
static void singerPerformanceQualification() {
    using P=arverb::Parameter;
    using namespace armix::builtin_fx;
    constexpr int n=128;
    int insertCases=0, partitionCases=0;
    for(int fs:{44100,48000,96000}) {
        for(std::size_t program=0;program<reverbSisFactoryPrograms.size();++program) {
            const auto& preset=reverbSisFactoryPrograms[program];
            if(preset.voicing<5)continue;
            for(float mix:{preset.values[0],.35f,.50f,.65f}) {
                arverb::Engine separate,inPlace;
                for(auto* e:{&separate,&inPlace}) {
                    for(std::size_t i=0;i<preset.values.size();++i)e->setParameter(static_cast<P>(i),preset.values[i]);
                    e->setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));
                    e->setParameter(P::Mix,mix);e->setVoicing(static_cast<unsigned>(preset.voicing));e->prepare(fs,true);
                }
                std::array<float,n> l{},r{},a{},b{},c{},d{};
                double inputEnergy=0.,monoEnergy=0.,wetEnergy=0.;
                float peak=0.f,inputPeak=0.f;
                const float dry=1.f-mix*mix*mix;
                for(int block=0;block<2*fs/n;++block) {
                    for(int i=0;i<n;++i) {
                        const double t=double(block*n+i)/fs;
                        // Phrase activity, silence and note transitions;
                        // independently varying stereo content, nominal level.
                        const double env=.5-.5*std::cos(6.283185307179586*2.*t);
                        const double voice=.18*std::sin(6.283185307179586*173.*t)+
                            .07*std::sin(6.283185307179586*519.*t)+.035*std::sin(6.283185307179586*1903.*t);
                        l[i]=float(env*voice);
                        r[i]=float(env*(.94*voice+.012*std::sin(6.283185307179586*271.*t)));
                    }
                    c=l;d=r;
                    separate.process(l.data(),r.data(),a.data(),b.data(),n);
                    inPlace.process(c.data(),d.data(),c.data(),d.data(),n);
                    for(int i=0;i<n;++i) {
                        check(a[i]==c[i]&&b[i]==d[i],"Singer in-place equals separate PCM");
                        check(std::isfinite(c[i])&&std::isfinite(d[i]),"Singer insert finite");
                        peak=std::max(peak,std::max(std::abs(c[i]),std::abs(d[i])));
                        inputPeak=std::max(inputPeak,std::max(std::abs(l[i]),std::abs(r[i])));
                        const double x=.5*(double(l[i])+r[i]),y=.5*(double(c[i])+d[i]);
                        inputEnergy+=x*x;monoEnergy+=y*y;
                        wetEnergy+=(y-dry*x)*(y-dry*x);
                    }
                }
                check(inputEnergy>1.e-8&&monoEnergy>1.e-8&&wetEnergy>1.e-8,"Singer insert dry/wet/mono measurable");
                check(peak<1.f,"Singer nominal input headroom (not full-scale guarantee)");
                std::printf("Singer insert program=%zu rate=%d mix=%.3f inputPeak=%.6f outputPeak=%.6f monoRmsRatio=%.5f wetToDirectDb=%.3f\n",
                    program,fs,mix,inputPeak,peak,std::sqrt(monoEnergy/inputEnergy),
                    10.*std::log10(wetEnergy/(dry*dry*inputEnergy)));
                ++insertCases;
            }
        }
        // Identical sample-aligned control events. Deliberately vary callback
        // partitioning, but not coefficient-rate controls: those are explicitly
        // coalesced at callback boundaries and not promised sample-invariant.
        // This locks down gain/profile/algorithm/tap transitions and history.
        for(unsigned mode=0;mode<4;++mode) {
            arverb::Engine large,small;
            for(auto* e:{&large,&small}) {
                const auto& preset=reverbSisFactoryPrograms[17];
                for(std::size_t i=0;i<preset.values.size();++i)e->setParameter(static_cast<P>(i),preset.values[i]);
                e->setAlgorithm(static_cast<arverb::Algorithm>(mode));
                e->setVoicing(5);e->prepare(fs,true);
            }
            constexpr int window=2048;
            std::array<float,window> l{},r{},a{},b{},c{},d{};
            constexpr std::array<int,7> chunks{{1,17,32,63,128,255,513}};
            double energy=0.;
            for(int event=0;event<24;++event) {
                for(auto* e:{&large,&small}) {
                    e->setVoicing(event%5==0?4u:event%5==1?5u:event%5==2?7u:event%5==3?8u:9u);
                    e->setParameter(P::Mix,event%2==0?.23f:.65f);
                    e->setParameter(P::PreDelayMs,event%2==0?8.f:150.f);
                    e->setParameter(P::Width,event%2==0?1.f:1.15f);
                    e->setAlgorithm(static_cast<arverb::Algorithm>((mode+event)%4));
                }
                for(int i=0;i<window;++i) {
                    const double t=double(event*window+i)/fs;
                    l[i]=float(.16*std::sin(6.283185307179586*173.*t));
                    r[i]=float(.12*std::sin(6.283185307179586*241.*t));
                }
                large.process(l.data(),r.data(),a.data(),b.data(),window);
                for(int pos=0,k=0;pos<window;++k) {
                    const int count=std::min(chunks[k%chunks.size()],window-pos);
                    small.process(l.data()+pos,r.data()+pos,c.data()+pos,d.data()+pos,count);
                    pos+=count;
                }
                for(int i=0;i<window;++i) {
                    check(std::isfinite(a[i])&&std::isfinite(b[i]),"Singer transition finite");
                    check(a[i]==c[i]&&b[i]==d[i],"Singer sample-aligned transition partition invariant");
                    energy+=double(a[i])*a[i]+double(b[i])*b[i];
                }
            }
            check(energy>1.e-8,"Singer partition comparison non-silent");
            ++partitionCases;
        }
    }
    check(insertCases==192&&partitionCases==12,"Singer performance case coverage");
    std::printf("PASS Singer Performance: %d insert/in-place/headroom cases, %d exact callback-partition transition cases\n",insertCases,partitionCases);
}
// Singer-first ordinary insert. Independent pure-wet and dry endpoints
// reconstruct mixed PCM; verifies timing, polarity and no duplicate dry.
// Synthetic voiced probes are not a proof of phase-free sound for all inputs.
static void angelicInsertQualification() {
    using P=arverb::Parameter;
    const auto& preset=armix::builtin_fx::reverbSisFactoryPrograms.back();
    check(preset.voicing==8,"Fresh Air factory profile");
    constexpr int n=128;
    for(int fs:{44100,48000,96000}) {
        for(float mix:{.15f,.28f,.50f}) {
            arverb::Engine dry,wet,insert,split;
            for(auto* e:{&dry,&wet,&insert,&split}) {
                for(std::size_t i=0;i<preset.values.size();++i)
                    e->setParameter(static_cast<P>(i),preset.values[i]);
                e->setVoicing(static_cast<unsigned>(preset.voicing));
                e->setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));
                e->setParameter(P::Mix,e==&dry?0.f:e==&wet?1.f:mix);
                e->prepare(fs,true);
            }
            std::array<float,n> l{},r{},a{},b{},c{},d{},x{},y{},u{},v{};
            const double dg=1.-double(mix)*mix*mix;
            const double wg=std::sin(1.5707963267948966*mix)/1.5;
            double dryEnergy=0,monoEnergy=0,wetEnergy=0,cross=0;
            for(int block=0;block<2*fs/n;++block) {
                for(int i=0;i<n;++i) {
                    const double time=double(block*n+i)/fs;
                    const double env=time<.2?0.:time<1.5?1.:0.;
                    const double voice=env*(.16*std::sin(6.283185307179586*173.*time)+
                        .07*std::sin(6.283185307179586*519.*time)+
                        .025*std::sin(6.283185307179586*1903.*time));
                    l[i]=r[i]=float(voice);
                }
                if(block==0){l[0]=.3f;r[0]=-.17f;}
                dry.process(l.data(),r.data(),a.data(),b.data(),n);
                wet.process(l.data(),r.data(),c.data(),d.data(),n);
                insert.process(l.data(),r.data(),x.data(),y.data(),n);
                u=l;v=r;
                split.process(u.data(),v.data(),u.data(),v.data(),17);
                split.process(u.data()+17,v.data()+17,u.data()+17,v.data()+17,n-17);
                for(int i=0;i<n;++i) {
                    check(a[i]==l[i]&&b[i]==r[i],"Angelic exact zero-delay dry");
                    check(x[i]==u[i]&&y[i]==v[i],"Angelic partition/in-place parity");
                    check(std::isfinite(x[i])&&std::isfinite(y[i]),"Angelic finite");
                    check(std::abs(x[i]-(dg*l[i]+wg*c[i]))<2e-6 &&
                          std::abs(y[i]-(dg*r[i]+wg*d[i]))<2e-6,
                          "Angelic independent dry plus wet summing");
                    if(block==0&&i==0)
                        check(c[i]==0.f&&d[i]==0.f&&x[i]>0.f&&y[i]<0.f,
                              "Angelic cold onset no wet dry leak or polarity inversion");
                    if(block*n+i>fs/2&&block*n+i<fs*14/10) {
                        const double direct=dg*.5*(l[i]+r[i]);
                        const double residual=wg*.5*(c[i]+d[i]);
                        const double mono=.5*(x[i]+y[i]);
                        dryEnergy+=direct*direct;wetEnergy+=residual*residual;
                        monoEnergy+=mono*mono;cross+=direct*residual;
                    }
                }
            }
            check(dryEnergy>0&&wetEnergy>1e-9,"Angelic audible wet residual");
            check(monoEnergy>.64*dryEnergy,"Angelic nominal voiced mono retention");
            std::printf("Angelic fs=%d mix=%.2f mono/direct=%.3f dB wet/direct=%.3f dB corr=%.4f\n",
                fs,mix,10.*std::log10(monoEnergy/dryEnergy),
                10.*std::log10(wetEnergy/dryEnergy),cross/std::sqrt(dryEnergy*wetEnergy));
        }
    }
    std::puts("PASS Angelic: 9 real insert endpoint/summing/partition/mono cases");
}

// Offline, time-invariant impulse probe (Duck=ModDepth=0). Not an
// all-input phase guarantee or a perceptual rating. Report signed extrema
// and fifth percentile of actual coherent mono transfer at 96 log points.
static void angelicPhaseDensityQualification() {
    using P=arverb::Parameter;
    constexpr double pi=3.14159265358979323846;
    const auto& preset=armix::builtin_fx::reverbSisFactoryPrograms.back();
    for(int fs:{44100,48000,96000}) {
        const int total=4*fs;
        std::array<std::vector<double>,4> mono,side;
        for(unsigned profile:{5u,6u,7u,8u}) {
            const int k=int(profile-5);
            mono[k].resize(total);side[k].resize(total);
            arverb::Engine e;
            for(std::size_t i=0;i<preset.values.size();++i)
                e.setParameter(static_cast<P>(i),preset.values[i]);
            e.setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));
            e.setVoicing(profile);e.setParameter(P::Mix,1.f);
            e.setParameter(P::DuckAmount,0.f);e.setParameter(P::ModDepthMs,0.f);
            e.prepare(fs,true);
            std::array<float,128> l{},r{},a{},b{};
            for(int pos=0;pos<total;pos+=128) {
                l.fill(0.f);r.fill(0.f);if(pos==0)l[0]=r[0]=.5f;
                int n=std::min(128,total-pos);
                e.process(l.data(),r.data(),a.data(),b.data(),n);
                for(int j=0;j<n;++j) {
                    check(std::isfinite(a[j])&&std::isfinite(b[j]),"phase probe finite");
                    mono[k][pos+j]=double(a[j])+b[j]; // normalized by .5 excitation
                    side[k][pos+j]=double(a[j])-b[j];
                }
            }
            check(mono[k][0]==0.&&side[k][0]==0.,"pure wet cold onset");
            for(double mix:{.28,.50,.65}) {
                const double dry=1.-mix*mix*mix;
                const double q=std::clamp(2.*mix-1.,0.,1.);
                const double wet=std::sin(pi*.5*mix)*(1.+.5*q*q*(3.-2.*q))/1.5;
                std::array<double,96> db{};
                for(std::size_t i=0;i<db.size();++i) {
                    const double hz=100.*std::pow(80.,double(i)/(db.size()-1));
                    const double w=2.*pi*hz/fs;
                    // Goertzel-style backward Horner evaluation of H(z).
                    const double co=std::cos(w),si=-std::sin(w);
                    double re=0.,im=0.;
                    for(int j=total-1;j>=0;--j) {
                        const double next=mono[k][j]+co*re-si*im;
                        im=si*re+co*im;re=next;
                    }
                    const double mag=std::hypot(dry+wet*re,wet*im)/dry;
                    db[i]=20.*std::log10(std::max(mag,1e-12));
                    check(std::isfinite(db[i]),"phase response finite");
                }
                std::sort(db.begin(),db.end());
                std::printf("Angelic phase fs=%d profile=%u mix=%.2f minDb=%.3f p05Db=%.3f medianDb=%.3f maxDb=%.3f\n",
                    fs,profile,mix,db.front(),db[4],db[48],db.back());
            }
            // Unweighted normalized echo density: fraction beyond one
            // centered standard deviation / Gaussian expectation .31731.
            for(int ms:{100,200,400,800}) {
                const int begin=fs*ms/1000,n=fs/50;
                double mean=0.,var=0.;
                for(int j=0;j<n;++j)mean+=mono[k][begin+j];
                mean/=n;
                for(int j=0;j<n;++j){double x=mono[k][begin+j]-mean;var+=x*x;}
                const double sd=std::sqrt(var/n);int beyond=0;
                check(sd>0.,"nonzero tail density window");
                for(int j=0;j<n;++j)if(std::abs(mono[k][begin+j]-mean)>sd)++beyond;
                std::printf("Angelic density fs=%d profile=%u timeMs=%d ned=%.4f\n",
                    fs,profile,ms,double(beyond)/n/.3173105079);
            }
        }
        // At settled zero Width, filter state must not leak into stereo.
        // Compare two independent identical engines at Width=0 vs 1.6;
        // their mono sum must agree (up to float recombination rounding).
        arverb::Engine narrow,wide;
        for(auto* e:{&narrow,&wide}) {
            for(std::size_t i=0;i<preset.values.size();++i)
                e->setParameter(static_cast<P>(i),preset.values[i]);
            e->setAlgorithm(arverb::Algorithm::Plate);e->setVoicing(8);
            e->setParameter(P::Mix,.28f);
            e->setParameter(P::Width,e==&narrow?0.f:1.6f);e->prepare(fs,true);
        }
        std::array<float,128> l{},r{},a{},b{},c{},d{};
        double sideEnergy=0.;
        for(int pos=0;pos<2*fs;pos+=128) {
            for(int j=0;j<128;++j)l[j]=r[j]=float(.15*std::sin(2*pi*173*(pos+j)/fs));
            narrow.process(l.data(),r.data(),a.data(),b.data(),128);
            wide.process(l.data(),r.data(),c.data(),d.data(),128);
            for(int j=0;j<128;++j) {
                check(a[j]==b[j],"zero width exact mono for mono input");
                check(std::abs(double(a[j])+b[j]-c[j]-d[j])<2e-6,"width independent mono sum");
                sideEnergy+=double(c[j]-d[j])*(c[j]-d[j]);
            }
        }
        check(sideEnergy>1e-8,"wide side actually present");
        wide.setParameter(P::Width,0.f);
        for(int pos=0;pos<fs;pos+=128) {
            for(int j=0;j<128;++j)l[j]=r[j]=float(.15*std::sin(2*pi*173*(pos+j)/fs));
            narrow.process(l.data(),r.data(),a.data(),b.data(),128);
            wide.process(l.data(),r.data(),c.data(),d.data(),128);
            if(pos>fs*3/4)for(int j=0;j<128;++j) {
                check(c[j]==d[j],"live Width zero exact mono");
                check(a[j]==c[j]&&b[j]==d[j],"settled Width automation no side history");
            }
        }
    }
    // Live Mix endpoint, not only cold prepare; test worst high-rate
    // smoothing rounding and actual in-place PCM after a dense tail.
    for(int fs:{8000,44100,48000,96000,192000}) {
        arverb::Engine e;
        e.setVoicing(8);e.setParameter(P::Mix,.65f);e.prepare(fs,true);
        std::array<float,128> l{},r{};
        for(int pass=0;pass<2;++pass) {
            if(pass==1)e.setParameter(P::Mix,0.f);
            for(int pos=0;pos<fs;pos+=128) {
                l.fill(.125f);r.fill(-.1875f);
                e.process(l.data(),r.data(),l.data(),r.data(),128);
                if(pass==1&&pos>fs*3/4)
                    for(int j=0;j<128;++j)
                        check(l[j]==.125f&&r[j]==-.1875f,"automated Mix=0 exact dry");
            }
        }
    }
    std::puts("PASS Angelic phase diagnostics, width mono invariance, 5 live dry endpoints");
}

static void silkDeEsserQualification() {
    using arverb::detail::SilkDeEsser;
    constexpr double pi=3.14159265358979323846;
    for(int fs:{44100,48000,96000}) {
        for(float duck:{0.f,.25f,.65f}) {
            for(int hz:{250,1000,7300,10000}) {
                SilkDeEsser d;d.prepare(float(fs));
                double before=0.,after=0.;
                for(int i=0;i<fs;++i) {
                    const float in=float(.09*std::sin(2*pi*hz*i/fs));
                    float l=in,r=-in*.5f;
                    d.process(l,r,duck,1.f);
                    check(std::isfinite(l)&&std::isfinite(r),"Silk finite");
                    check(std::abs(r+.5f*l)<1e-6f,"Silk linked stereo");
                    if(duck==0.f)check(l==in&&r==-in*.5f,"Silk Duck zero exact");
                    if(i>fs/2){before+=double(in)*in;after+=double(l)*l;}
                }
                const double db=10.*std::log10(after/before);
                std::printf("Silk deess fs=%d duck=%.2f hz=%d attenuationDb=%.3f\n",fs,duck,hz,db);
                if(hz<=1000)check(std::abs(db)<.15,"Silk vowel body retained");
                if(hz==7300&&duck>0.f)check(db<-2.0&&db>-8.0,"Silk meaningful bounded ess attenuation");
                if(hz==10000&&duck>0.f)check(db<=.05&&db>-8.0,"Silk bounded upper ess");
                // Automation recovers after an existing hot ess; no state
                // freeze or abrupt dry-like gain change on Duck=0.
                for(int i=0;i<fs*2;++i) {
                    float l=.05f,r=-.03f;d.process(l,r,0.f,1.f);
                    if(i>fs)check(l==.05f&&r==-.03f,"Silk settled exact bypass");
                }
            }
        }
    }
    for(int fs:{8000,10000}) {
        SilkDeEsser d;d.prepare(float(fs));
        float l=.12f,r=-.13f;d.process(l,r,1.f,1.f);
        check(l==.12f&&r==-.13f,"Silk low rate no false sibilant band");
    }
    std::puts("PASS Silk de-esser: 36 spectral/stereo/bypass cases plus low-rate guards");
    // A voiced vowel plus a finite-duration ess. Retain the low component
    // while the high component is attenuated, then release to exact unity
    // even though Duck remains enabled. Test on two amplitudes, three rates.
    for(int fs:{44100,48000,96000})for(float level:{.05f,.16f}) {
        SilkDeEsser d;d.prepare(float(fs));
        double bodyBefore=0.,bodyAfter=0.,essBefore=0.,essAfter=0.;
        for(int i=0;i<2*fs;++i) {
            const float body=float(level*std::sin(2*pi*250*i/fs));
            const float ess=(i>=fs/2&&i<fs)?float(level*std::sin(2*pi*7300*i/fs)):0.f;
            float l=body+ess,r=l;
            d.process(l,r,.25f,1.f);
            check(l==r&&std::isfinite(l),"Silk mixed signal linked/finite");
            if(i>=3*fs/4&&i<fs) {
                // Orthogonal projections over a quarter second (both
                // frequencies complete integer periods at each rate).
                bodyBefore+=double(body+ess)*body;bodyAfter+=double(l)*body;
                essBefore+=double(body+ess)*ess;essAfter+=double(l)*ess;
            }
            if(i>fs*19/10)check(std::abs(l-body)<1.e-5f,"Silk vowel recovery with Duck active");
        }
        const double bodyDb=20.*std::log10(std::abs(bodyAfter/bodyBefore));
        const double essDb=20.*std::log10(std::abs(essAfter/essBefore));
        std::printf("Silk mixed fs=%d level=%.2f bodyDb=%.3f essDb=%.3f\n",fs,level,bodyDb,essDb);
        check(std::abs(bodyDb)<.25,"Silk concurrent vowel preservation");
        check(essDb<-.7&&essDb>-8.,"Silk mixed ess meaningful bounded attenuation");
    }
    std::puts("PASS Silk mixed vowel/ess: 6 cases, body and recovery");
}
static void speechFirstFactoryQualification() {
    using P=arverb::Parameter;
    using namespace armix::builtin_fx;
    const auto& mc=reverbSisFactoryPrograms[12];
    const ReverbSisFactoryProgram previous{2,{{.14f,27.f,.78f,.8f,.78f,8300.f,215.f,12800.f,.045f,.22f,1.02f,.4f,.42f}},4};
    constexpr double pi=3.14159265358979323846;
    check(mc.voicing==7&&mc.values[0]<=.12f&&mc.values[2]<.5f,"MC close speech factory");
    for(int fs:{44100,48000,96000}) {
        // Compare actual factory insert with the previous MC on a
        // deterministic voiced phrase with consonant bursts, then silence.
        // The dry gain is known analytically; remove it to measure wet only.
        auto current=mc;
        current.values[0]=.10f;current.values[11]=.18f;
        double total[3]{},gap[3]{},direct[3]{},side[3]{};
        for(int version=0;version<3;++version) {
            const auto& program=version==0?previous:version==1?mc:current;
            arverb::Engine engine;
            for(std::size_t i=0;i<program.values.size();++i)
                engine.setParameter(static_cast<P>(i),program.values[i]);
            engine.setAlgorithm(static_cast<arverb::Algorithm>(program.algorithm));
            engine.setVoicing(static_cast<unsigned>(program.voicing));
            engine.prepare(fs,true);
            const float mix=program.values[0],dry=1.f-mix*mix*mix;
            std::array<float,128> in{},l{},r{};
            for(int pos=0;pos<2*fs;pos+=128) {
                const int n=std::min(128,2*fs-pos);
                for(int j=0;j<n;++j) {
                    const int k=pos+j;const double t=double(k)/fs;
                    const double env=k<fs?std::min(1.,std::min(t*100.,(1.-t)*100.)):0.;
                    const double ess=(k>fs/3&&k<fs/2)?.045*std::sin(2*pi*7300*t):0.;
                    in[j]=float(env*(.13*std::cos(2*pi*150*t)+.075*std::sin(2*pi*300*t)+
                          .04*std::sin(2*pi*750*t)+.025*std::sin(2*pi*2450*t)+ess));
                }
                engine.process(in.data(),in.data(),l.data(),r.data(),n);
                for(int j=0;j<n;++j) {
                    check(std::isfinite(l[j])&&std::isfinite(r[j]),"MC finite");
                    check(std::abs(l[j])<1.f&&std::abs(r[j])<1.f,"MC nominal phrase headroom");
                    const double mid=.5*(double(l[j])+r[j]),wet=mid-dry*in[j];
                    total[version]+=wet*wet;
                    direct[version]+=double(dry*in[j])*dry*in[j];
                    const double s=.5*(double(l[j])-r[j]);side[version]+=s*s;
                    if(pos+j>fs+fs/5)gap[version]+=wet*wet;
                }
            }
            check(total[version]>1.e-8&&direct[version]>1.e-8,"MC non-silent ambience and direct");
        }
        const double wetDelta=10.*std::log10(total[1]/total[0]);
        const double gapDelta=10.*std::log10(std::max(1.e-30,gap[1])/std::max(1.e-30,gap[0]));
        const double wetDirect=10.*std::log10(total[1]/direct[1]);
        std::printf("MC speech fs=%d wetDeltaDb=%.3f gapDeltaDb=%.3f wetDirectDb=%.3f sideDeltaDb=%.3f\n",
                    fs,wetDelta,gapDelta,wetDirect,10.*std::log10(side[1]/side[0]));
        check(wetDelta<-3.,"MC lower ambience energy than previous factory");
        check(gapDelta<-6.,"MC reduced phrase-gap ringing");
        check(wetDirect<-15.,"MC direct speech dominance");
        const double lift=10.*std::log10(total[1]/total[2]);
        const double gapLift=10.*std::log10(std::max(1.e-30,gap[1])/std::max(1.e-30,gap[2]));
        std::printf("MC AMBIENCE LIFT fs=%d wetDb=%.3f gapDb=%.3f\n",fs,lift,gapLift);
        check(lift>.5&&lift<4.&&gapLift<4.,"MC modest ambience lift, not a new long tail");
    }
    std::puts("PASS MC speech-first: 3 rates, actual previous/current factory A/B");
}

// Isolate the coherent near return using 200ms predelay: the first 50ms
// contains only existing near taps, not the FDN or delayed early bank.
// Duck=0 makes all wet processing linear. Compare exact old/new profiles
// at identical controls, not two differently loud factory presets.
static void coherentEarlyQualification() {
    using P=arverb::Parameter;
    const auto& preset=armix::builtin_fx::reverbSisFactoryPrograms.back();
    for(int fs:{44100,48000,96000}) {
        arverb::Engine old,now,off;
        for(auto* e:{&old,&now,&off}) {
            for(std::size_t i=0;i<preset.values.size();++i)
                e->setParameter(static_cast<P>(i),preset.values[i]);
            e->setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));
            e->setVoicing(e==&old?6u:7u);
            e->setParameter(P::Mix,1.f);
            e->setParameter(P::PreDelayMs,200.f);
            e->setParameter(P::DuckAmount,0.f);
            e->setParameter(P::ModDepthMs,0.f);
            if(e==&off)e->setParameter(P::EarlyLevel,0.f);
            e->prepareWetReturn(fs,true);
        }
        std::array<float,128> in{},a{},b{},c{},d{},u{},v{};
        double midOld=0.,midNew=0.,sideRef=0.,sideError=0.,lateRef=0.,lateError=0.;
        for(int pos=0;pos<2*fs;pos+=128) {
            const int n=std::min(128,2*fs-pos);
            in.fill(0.f);if(pos==0)in[0]=.5f;
            old.process(in.data(),in.data(),a.data(),b.data(),n);
            now.process(in.data(),in.data(),c.data(),d.data(),n);
            off.process(in.data(),in.data(),u.data(),v.data(),n);
            for(int j=0;j<n;++j) {
                const double m0=.5*(double(a[j])+b[j]),m1=.5*(double(c[j])+d[j]);
                const double s0=.5*(double(a[j])-b[j]),s1=.5*(double(c[j])-d[j]);
                check(std::isfinite(m1)&&std::isfinite(s1),"Coherent finite");
                if(pos+j<fs/20) {
                    midOld+=m0*m0;midNew+=m1*m1;
                    sideRef+=s0*s0;sideError+=(s1-s0)*(s1-s0);
                    check(u[j]==0.f&&v[j]==0.f,"Early zero no near leakage");
                }
                if(pos+j>fs*3/5) {
                    lateRef+=m0*m0+s0*s0;
                    lateError+=(m1-m0)*(m1-m0)+(s1-s0)*(s1-s0);
                }
            }
        }
        check(midOld>1e-10&&midNew>1e-10&&sideRef>1e-10&&lateRef>1e-10,"Coherent probe non-silent");
        const double midDb=10.*std::log10(midNew/midOld);
        std::printf("COHERENT fs=%d earlyMidDb=%.4f sideErrorRatio=%.9g lateErrorRatio=%.9g\n",
                    fs,midDb,sideError/sideRef,lateError/lateRef);
        check(midDb<-.15&&midDb>-6.1,"Coherent reduced near center, bounded");
        check(sideError/sideRef<1.e-8,"Coherent early side preservation");
        check(lateError/lateRef<1.e-8,"Coherent late diffuse tank unchanged");
    }
    std::puts("PASS Coherent Silk: 3 rates, isolated early center and preserved side/late");
}

// Compare at identical controls, not louder Mix settings. Disable Early to
// isolate late return and Duck/modulation for steady spectral evidence.
// Additional active wet sibilance and near support probes retain real paths.
static void freshAirQualification() {
    using P=arverb::Parameter;
    const auto& p=armix::builtin_fx::reverbSisFactoryPrograms.back();
    constexpr double pi=3.14159265358979323846;
    for(int fs:{44100,48000,96000}) {
        auto energy=[&](unsigned profile,int hz,float duck,float highCut) {
            arverb::Engine e;
            for(std::size_t i=0;i<p.values.size();++i)e.setParameter(static_cast<P>(i),p.values[i]);
            e.setVoicing(profile);e.setAlgorithm(static_cast<arverb::Algorithm>(p.algorithm));
            e.setParameter(P::Mix,1.f);e.setParameter(P::EarlyLevel,0.f);
            e.setParameter(P::ModDepthMs,0.f);e.setParameter(P::DuckAmount,duck);
            e.setParameter(P::HighCutHz,highCut);e.prepareWetReturn(fs,true);
            std::array<float,128> in{},l{},r{};double power=0.;
            for(int pos=0;pos<4*fs;pos+=128) {
                const int n=std::min(128,4*fs-pos);
                for(int i=0;i<n;++i)in[i]=float(.18*std::sin(2*pi*hz*(pos+i)/fs));
                e.process(in.data(),in.data(),l.data(),r.data(),n);
                for(int i=0;i<n;++i) {
                    check(std::isfinite(l[i])&&std::isfinite(r[i]),"Fresh finite");
                    if(pos+i>=3*fs)power+=double(l[i])*l[i]+double(r[i])*r[i];
                }
            }
            check(power>1.e-12,"Fresh measurable tone");
            return power;
        };
        double body=0.,air=0.;
        for(int hz:{250,1000,3500,7300,10000,12500}) {
            const double gain=10.*std::log10(energy(8,hz,0.f,15500.f)/energy(7,hz,0.f,15500.f));
            std::printf("FRESH TONE fs=%d hz=%d gainDb=%.3f\n",fs,hz,gain);
            if(hz==250)body=gain;
            if(hz==10000)air=gain;
            check(gain>1.8&&gain<9.,"Fresh useful bounded late gain");
        }
        check(air-body>2.,"Fresh audible air relative to body");
        const double dark=10.*std::log10(energy(8,10000,0.f,4500.f)/energy(7,10000,0.f,4500.f));
        check(std::abs(dark-20.*std::log10(1.35))<.02,"Fresh dark shelf remains closed");
        const double ess=10.*std::log10(energy(8,7300,.65f,15500.f)/energy(8,7300,0.f,15500.f));
        std::printf("FRESH BALANCE fs=%d airMinusBodyDb=%.3f darkGainDb=%.3f activeEssDb=%.3f\n",fs,air-body,dark,ess);
        check(ess<-2.,"Fresh wet self-keyed ess protection");
        // Near support (200ms predelay isolates near reflections).
        double near[2]{};
        for(unsigned profile:{7u,8u}) {
            arverb::Engine e;
            for(std::size_t i=0;i<p.values.size();++i)e.setParameter(static_cast<P>(i),p.values[i]);
            e.setAlgorithm(static_cast<arverb::Algorithm>(p.algorithm));e.setVoicing(profile);
            e.setParameter(P::Mix,1.f);e.setParameter(P::PreDelayMs,200.f);
            e.setParameter(P::ModDepthMs,0.f);e.setParameter(P::DuckAmount,0.f);
            e.prepareWetReturn(fs,true);
            std::array<float,128> in{},l{},r{};
            for(int pos=0;pos<fs/20;pos+=128) {
                const int n=std::min(128,fs/20-pos);
                in.fill(0.f);if(pos==0)in[0]=.5f;
                e.process(in.data(),in.data(),l.data(),r.data(),n);
                for(int i=0;i<n;++i)near[profile-7]+=double(l[i])*l[i]+double(r[i])*r[i];
            }
        }
        const double support=10.*std::log10(near[1]/near[0]);
        std::printf("FRESH SUPPORT fs=%d nearEnergyDb=%.3f\n",fs,support);
        check(support>5.&&support<15.,"Fresh meaningful near support");
    }
    std::puts("PASS Fresh Air: three-rate matched wet spectral, dark, ess and near support A/B");
}

// Actual Krenyess: mixed vowel/ess, upper air, dry onset, final sum and unchanged tank excitation.
static void postSumSilkQualification() {
    using P=arverb::Parameter;
    using arverb::detail::PostSumSilkGuard;
    constexpr double pi=3.14159265358979323846;
    const auto& preset=armix::builtin_fx::reverbSisFactoryPrograms[0];
    check(preset.voicing==9,"Krenyess Post-Sum Silk identity");
    const float duck=preset.values[static_cast<unsigned>(P::DuckAmount)];
    for(int fs:{44100,48000,96000}) {
        for(int hz:{5500,7300,9000,12500}) {
            PostSumSilkGuard guard;guard.prepare(float(fs));
            double bodyBefore=0.,bodyAfter=0.,essBefore=0.,essAfter=0.,quadrature=0.;
            for(int i=0;i<2*fs;++i) {
                const float body=float(.12*std::sin(2*pi*250*i/fs));
                const float ess=i>=fs/2&&i<fs?float(.12*std::sin(2*pi*hz*i/fs)):0.f;
                float l=body+ess,r=-.5f*l;
                guard.process(l,r,duck,1.f);
                check(std::isfinite(l)&&std::abs(r+.5f*l)<1.e-6f,"Post-Sum Silk stereo link");
                if(i>=3*fs/4&&i<fs) {
                    bodyBefore+=double(body)*body;bodyAfter+=double(l)*body;
                    essBefore+=double(ess)*ess;essAfter+=double(l)*ess;
                    quadrature+=double(l)*.12*std::cos(2*pi*hz*i/fs);
                }
                if(i>fs*19/10)check(std::abs(l-body)<1.e-5f,"Post-Sum Silk vowel recovery");
            }
            const double bodyDb=20.*std::log10(std::abs(bodyAfter/bodyBefore));
            const double essDb=20.*std::log10(std::hypot(essAfter,quadrature)/essBefore);
            std::printf("POST-SUM SILK fs=%d hz=%d bodyDb=%.3f essDb=%.3f\n",fs,hz,bodyDb,essDb);
            check(std::abs(bodyDb)<.15,"Post-Sum Silk concurrent body");
            if(hz==12500)check(std::abs(essDb)<.35,"Post-Sum Silk upper air remains open");
            else check(essDb<-1.&&essDb>-7.,"Post-Sum Silk meaningful light ess control");
        }
        arverb::Engine old,now,bypass,off,offOld;
        for(auto* e:{&old,&now,&bypass,&off,&offOld}) {
            for(std::size_t i=0;i<preset.values.size();++i)
                e->setParameter(static_cast<P>(i),preset.values[i]);
            e->setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));
            e->setVoicing(e==&old||e==&offOld?8u:9u);
            if(e==&old||e==&now) {
                e->setParameter(P::EarlyLevel,0.f);e->setParameter(P::PreDelayMs,200.f);
            }
            if(e==&bypass)e->setParameter(P::Mix,0.f);
            if(e==&off||e==&offOld)e->setParameter(P::DuckAmount,0.f);
            e->prepare(fs,true);
        }
        std::array<float,128> in{},a{},b{},c{},d{},x{},y{},u{},v{},w{},z{};
        PostSumSilkGuard reference;reference.prepare(float(fs));
        double oldEss=0.,newEss=0.,newQuadrature=0.,oldBody=0.,newBody=0.;
        for(int pos=0;pos<fs/5;pos+=128) {
            const int n=std::min(128,fs/5-pos);
            for(int i=0;i<n;++i)in[i]=float(.12*std::sin(2*pi*250*(pos+i)/fs)+.12*std::sin(2*pi*7300*(pos+i)/fs));
            old.process(in.data(),in.data(),a.data(),b.data(),n);
            now.process(in.data(),in.data(),c.data(),d.data(),n);
            bypass.process(in.data(),in.data(),x.data(),y.data(),n);
            off.process(in.data(),in.data(),u.data(),v.data(),n);
            offOld.process(in.data(),in.data(),w.data(),z.data(),n);
            for(int i=0;i<n;++i) {
                check(x[i]==in[i]&&y[i]==in[i],"Post-Sum Silk exact Mix zero");
                check(u[i]==w[i]&&v[i]==z[i],"Post-Sum Silk exact Duck zero legacy PCM");
                // Before delayed wet arrival, the final-sum guard must
                // match an independent guard on the actual gain-scaled PCM.
                float expectedL=a[i],expectedR=b[i];
                reference.process(expectedL,expectedR,duck,1.f);
                check(std::abs(c[i]-expectedL)<2.e-6f&&std::abs(d[i]-expectedR)<2.e-6f,
                      "Post-Sum Silk follows audible output, not input");
                // 80ms window, 20 cycles of body and 584 of ess, before wet.
                if(pos+i>=fs*6/100&&pos+i<fs*14/100) {
                    const double t=double(pos+i)/fs,h=std::sin(2*pi*7300*t),low=std::sin(2*pi*250*t);
                    oldEss+=a[i]*h;newEss+=c[i]*h;newQuadrature+=c[i]*std::cos(2*pi*7300*t);
                    oldBody+=a[i]*low;newBody+=c[i]*low;
                }
            }
        }
        const double dryDb=20.*std::log10(std::hypot(newEss,newQuadrature)/std::abs(oldEss));
        const double dryBody=20.*std::log10(std::abs(newBody/oldBody));
        std::printf("POST-SUM SILK INSERT fs=%d dryEssDb=%.3f bodyDb=%.3f\n",fs,dryDb,dryBody);
        check(dryDb<-3.&&dryDb>-7.&&std::abs(dryBody)<.15,"Krenyess direct ess and body");
        // A wet-only return has no external dry signal in this engine.
        // It must match an insert at 100% Mix and control delayed esses
        // even after the source has stopped. Compare active vs Duck=0.
        arverb::Engine wetOn,wetOff,fullInsert;
        for(auto* e:{&wetOn,&wetOff,&fullInsert}) {
            for(std::size_t i=0;i<preset.values.size();++i)
                e->setParameter(static_cast<P>(i),preset.values[i]);
            e->setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));
            e->setVoicing(9u);
            e->setParameter(P::Mix,1.f);
            if(e==&wetOff)e->setParameter(P::DuckAmount,0.f);
            if(e==&fullInsert)e->prepare(fs,true);else e->prepareWetReturn(fs,true);
        }
        double wetEnergy[2]{};
        for(int pos=0;pos<3*fs;pos+=128) {
            const int n=std::min(128,3*fs-pos);
            for(int i=0;i<n;++i)in[i]=float(.12*std::sin(2*pi*7300*(pos+i)/fs));
            wetOn.process(in.data(),in.data(),a.data(),b.data(),n);
            wetOff.process(in.data(),in.data(),c.data(),d.data(),n);
            fullInsert.process(in.data(),in.data(),x.data(),y.data(),n);
            for(int i=0;i<n;++i) {
                check(a[i]==x[i]&&b[i]==y[i],"Post-Sum Silk pure wet identity");
                if(pos+i>=2*fs) {
                    wetEnergy[0]+=double(c[i])*c[i]+double(d[i])*d[i];
                    wetEnergy[1]+=double(a[i])*a[i]+double(b[i])*b[i];
                }
            }
        }
        const double wetDb=10.*std::log10(wetEnergy[1]/wetEnergy[0]);
        std::printf("POST-SUM SILK WET fs=%d activeEssDb=%.3f\n",fs,wetDb);
        check(std::isfinite(wetDb)&&wetDb<-2.,"Post-Sum Silk delayed wet ess protection");

        // Strong topology regression: excite both identical FDNs with a
        // sibilant burst, while only one uses post-sum de-essing. Switch
        // back to profile 8 before any audible reflection arrives.
        // After the morph the delayed tails must match: a source-side
        // de-esser would have permanently changed the stored excitation.
        arverb::Engine legacyTank,postTank;
        for(auto* e:{&legacyTank,&postTank}) {
            for(std::size_t i=0;i<preset.values.size();++i)
                e->setParameter(static_cast<P>(i),preset.values[i]);
            e->setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));
            e->setVoicing(e==&legacyTank?8u:9u);
            e->setParameter(P::EarlyLevel,0.f);
            e->setParameter(P::PreDelayMs,200.f);
            e->prepare(fs,true);
        }
        const int burstEnd=fs*6/100;
        double tailEnergy=0.,difference=0.;
        for(int pos=0;pos<fs; ) {
            if(pos==burstEnd)postTank.setVoicing(8u);
            const int n=std::min(128,(pos<burstEnd?burstEnd:fs)-pos);
            for(int i=0;i<n;++i)in[i]=pos+i<burstEnd?
                float(.12*std::sin(2*pi*7300*(pos+i)/fs)):0.f;
            legacyTank.process(in.data(),in.data(),a.data(),b.data(),n);
            postTank.process(in.data(),in.data(),c.data(),d.data(),n);
            for(int i=0;i<n;++i)if(pos+i>=fs/5) {
                tailEnergy+=double(a[i])*a[i]+double(b[i])*b[i];
                const double dl=double(a[i])-c[i],dr=double(b[i])-d[i];
                difference+=dl*dl+dr*dr;
            }
            pos+=n;
        }
        std::printf("POST-SUM SILK TANK fs=%d energy=%.9g difference=%.9g\n",fs,tailEnergy,difference);
        check(tailEnergy>1.e-12&&difference<=tailEnergy*1.e-8,
              "Post-Sum Silk never alters reverb excitation");
    }
    for(int fs:{8000,16000}) {
        PostSumSilkGuard guard;guard.prepare(float(fs));
        float l=.12f,r=-.13f;guard.process(l,r,1.f,1.f);
        check(l==.12f&&r==-.13f,"Post-Sum Silk unavailable band bypass");
    }
    std::puts("PASS Post-Sum Silk: mixed ess, air/body, actual dry onset, pure wet and unchanged excitation, Mix/Duck endpoints");
}

// FIELD regression: actual previous/current factory PCM, stationary mono
// impulse response at nominal Mix (Duck/ModDepth=0). Two-second observation,
// not a guarantee of phase-free reverb or external monitoring alignment.
static void factoryDirectFocusQualification() {
    using P=arverb::Parameter;
    using namespace armix::builtin_fx;
    constexpr double pi=3.14159265358979323846;
    constexpr std::array<std::array<float,2>,20> previous{{{{0.24f,0.4f}},{{0.26f,0.42f}},{{0.2f,0.39f}},{{0.27f,0.31f}},{{0.2f,0.52f}},{{0.25f,0.31f}},{{0.23f,0.38f}},{{0.28f,0.3f}},{{0.2f,0.48f}},{{0.25f,0.38f}},{{0.19f,0.66f}},{{0.27f,0.28f}},{{0.10f,0.18f}},{{0.22f,0.38f}},{{0.25f,0.31f}},{{0.24f,0.4f}},{{.18f,.48f}},{{.23f,.44f}},{{.26f,.37f}},{{.28f,.32f}}}};
    constexpr int bins=64;
    int improved=0,cases=0;
    for(int fs:{44100,48000,96000}) {
        for(std::size_t id=0;id<reverbSisFactoryPrograms.size();++id) {
            if(id>=8&&id<=12)continue;
            const auto& preset=reverbSisFactoryPrograms[id];
            check(preset.values[0]<previous[id][0]&&preset.values[11]<previous[id][1],
                  "Direct Focus factory reduces Mix and early only");
            std::array<double,2> p05{},worst{},coloration{},near{},late{};
            for(int v=0;v<2;++v) {
                arverb::Engine engine;
                for(std::size_t p=0;p<preset.values.size();++p)
                    engine.setParameter(static_cast<P>(p),preset.values[p]);
                engine.setAlgorithm(static_cast<arverb::Algorithm>(preset.algorithm));
                engine.setVoicing(static_cast<unsigned>(preset.voicing));
                const double mix=v?preset.values[0]:previous[id][0];
                engine.setParameter(P::Mix,float(mix));
                engine.setParameter(P::EarlyLevel,v?preset.values[11]:previous[id][1]);
                engine.setParameter(P::DuckAmount,0.f);
                engine.setParameter(P::ModDepthMs,0.f);
                engine.prepare(fs,true);
                const double dry=1.-mix*mix*mix;
                std::array<float,128> in{},l{},r{};
                std::vector<double> h(2*fs);
                for(int pos=0;pos<2*fs;pos+=128) {
                    const int n=std::min(128,2*fs-pos);
                    in.fill(0.f);if(pos==0)in[0]=.5f;
                    engine.process(in.data(),in.data(),l.data(),r.data(),n);
                    for(int j=0;j<n;++j) {
                        const int k=pos+j;
                        h[k]=(double(l[j])+r[j])/dry;
                        check(std::isfinite(h[k]),"Direct Focus finite mono impulse");
                        if(k==0)check(std::abs(h[k]-1.)<2.e-6,"Direct Focus dry frame zero");
                        if(k>0&&k<fs/40)near[v]+=h[k]*h[k];
                        if(k>=fs/2)late[v]+=h[k]*h[k];
                    }
                }
                std::array<double,bins> db{};
                for(int k=0;k<bins;++k) {
                    const double hz=100.*std::pow(80.,double(k)/(bins-1));
                    const double w=2.*pi*hz/fs,co=std::cos(w),si=std::sin(w);
                    double s1=0.,s2=0.;
                    for(double x:h){const double s0=x+2.*co*s1-s2;s2=s1;s1=s0;}
                    db[k]=20.*std::log10(std::max(1.e-12,std::hypot(s1-co*s2,si*s2)));
                    check(std::isfinite(db[k]),"Direct Focus finite transfer");
                    coloration[v]+=db[k]*db[k]/bins;
                }
                std::sort(db.begin(),db.end());
                p05[v]=db[3];worst[v]=db.front();coloration[v]=std::sqrt(coloration[v]);
            }
            check(near[0]>0.&&near[1]>0.&&late[0]>0.&&late[1]>0.,"Direct Focus measurable near/late");
            const double nearDb=10.*std::log10(near[1]/near[0]);
            const double lateDb=10.*std::log10(late[1]/late[0]);
            std::printf("DIRECT FOCUS id=%zu fs=%d p05 %.3f->%.3f worst %.3f->%.3f rmsColor %.3f->%.3f nearDb=%.3f lateDb=%.3f\n",
                        id,fs,p05[0],p05[1],worst[0],worst[1],coloration[0],coloration[1],nearDb,lateDb);
            check(nearDb<-1.5&&lateDb>-3.0&&lateDb<.1,
                  "Direct Focus reduces near more than retained late space");
            check(coloration[1]<=coloration[0]+.15,"Direct Focus no material RMS color regression");
            if(coloration[1]<coloration[0])++improved;
            ++cases;
        }
    }
    check(cases==45&&improved>=40,"Direct Focus broad factory mono color improvement");
    std::puts("PASS Direct Focus: 45 actual factory/rate mono transfer A/Bs");
}

int main() {
    factoryDirectFocusQualification();
    postSumSilkQualification();
    freshAirQualification();
    coherentEarlyQualification();
    speechFirstFactoryQualification();
    silkDeEsserQualification();
    angelicPhaseDensityQualification();
    angelicInsertQualification();
    singerPerformanceQualification();
    singerFeelQualification();
    studioFinishQualification();
    vocalAnchorQualification();
    for(int fs:{44100,48000,96000})for(unsigned mode=0;mode<4;++mode)signatureRetargetProbe(fs,mode);
    std::puts("PASS Signature latest-target matrix continuity: 12 exact PCM comparisons");
    for(float fs:{44100.f,48000.f,96000.f}) {
        const double body=albumToneGain(fs,150.f,2500.f,0.f);
        const double mud=albumToneGain(fs,380.f,2500.f,0.f);
        const double mid=albumToneGain(fs,1450.f,2500.f,0.f);
        const double air=albumToneGain(fs,10000.f,2500.f,0.f);
        const double ess=albumToneGain(fs,7000.f,7000.f,1.f)/albumToneGain(fs,7000.f,7000.f,0.f);
        std::printf("Reverb-Sis album fs=%.0f body=%.3f mud=%.3f mid=%.3f air=%.3f ess=%.3f\n",fs,body,mud,mid,air,ess);
        check(body>.90&&mud<.80&&mid<.80&&air>.96,"Album static contour preserves body and air");
        check(ess<.93&&ess>.50,"Album sibilance detector attenuates wet band");
        const double signatureBody=albumToneGain(fs,170.f,2500.f,0.f,1.f)/albumToneGain(fs,170.f,2500.f,0.f);
        const double signatureMud=albumToneGain(fs,380.f,2500.f,0.f,1.f)/mud;
        const double signatureEss=albumToneGain(fs,7000.f,7000.f,1.f,1.f)/albumToneGain(fs,7000.f,7000.f,0.f,1.f);
        std::printf("Signature filter fs=%.0f bodyDelta=%.3f mudDelta=%.3f ess=%.3f\n",fs,signatureBody,signatureMud,signatureEss);
        check(signatureBody>1.17&&signatureBody<1.21&&signatureMud<1.06&&signatureEss<.93,
              "Signature broad body lift preserves mud and de-ess");
        for(int mode=0;mode<4;++mode)albumEngineProbe(fs,mode);
    }
    std::puts("PASS Reverb-Sis Album Ready contour, de-ess and live profile morph");
    // Exact fractional tap output vs independent original implementation,
    // including ring wrap, fractional values and both clamp boundaries.
    for(float fs:{8000.f,44100.f,48000.f,96000.f,192000.f}) {
        arverb::detail::Delay ring;
        ring.prepare(static_cast<std::size_t>(.132f*fs)+8);
        const std::array<float,6> delays{{0.f,1.f,4.73f*.001f*fs,
            14.9f*.001f*fs,126.1f*.001f*fs,1.e9f}};
        std::array<arverb::detail::Delay::FractionalTap,6> taps{};
        for(std::size_t k=0;k<taps.size();++k)taps[k]=ring.prepareTap(delays[k]);
        for(std::size_t i=0;i<ring.data.size()*2+17;++i) {
            for(std::size_t k=0;k<taps.size();++k) {
                const float s=std::clamp(delays[k],1.f,static_cast<float>(ring.data.size()-4));
                const auto integer=static_cast<std::size_t>(s);
                const float fraction=s-static_cast<float>(integer);
                const auto a=(ring.write-integer)&ring.mask,b=(a-1)&ring.mask;
                const float expected=ring.data[a]+(ring.data[b]-ring.data[a])*fraction;
                check(ring.readPrepared(taps[k])==expected,"prepared tap preserves fractional PCM");
            }
            ring.push(.2f*std::sin(static_cast<float>(i)*.071f));
        }
    }
    std::puts("PASS Reverb-Sis prepared stationary fractional taps (5 rates, ring wrap)");
    // Matched wet HP and unchanged tank for non-Classic modes. Normalize
    // 3x full-wet gain: only the musical shelf differs at open High Cut.
    for(int mode:{1,2,3}) {
        const double dark=wetTone(mode,9800.f,4000.f,true,true)/
                         (3.0*wetTone(mode,9800.f,4000.f,false,true));
        const double body=wetTone(mode,500.f,14500.f,true,true)/
                         (3.0*wetTone(mode,500.f,14500.f,false,true));
        const double air=wetTone(mode,9800.f,14500.f,true,true)/
                        (3.0*wetTone(mode,9800.f,14500.f,false,true));
        std::printf("Reverb-Sis fresh air mode=%d dark=%.4f body=%.4f air=%.4f\n",mode,dark,body,air);
        check(std::abs(dark-1.0)<.015&&std::abs(body-1.0)<.015,
              "dark and body remain calibrated");
        check(air>body*1.035&&air<1.20,"open high-cut adds bounded sparkle");
    }
    std::puts("PASS Reverb-Sis fresh air selective wet PCM");
    for(float fs:{44100.f,48000.f,96000.f}) {
        const double body=selectiveGain(fs,180.f,true);
        const double presence=selectiveGain(fs,2500.f,true);
        const double previous=selectiveGain(fs,2500.f,false);
        std::printf("Reverb-Sis de-mask fs=%.0f body=%.3f presence=%.3f old=%.3f\n",
                    fs,body,presence,previous);
        check(body>.96&&presence<previous-.05&&presence<body-.10,
              "stronger selective clearance preserves vocal body");
        for(int mode=0;mode<4;++mode)phraseDucking(fs,mode);
    }
    std::puts("PASS Reverb-Sis selective vocal dynamics and phrase bloom");
    // Verify the actual discrete-time knee, not an analog approximation.
    // Preserve sub-cutoff rejection and a monotonic high-pass response.
    for(float fs:{8000.f,44100.f,48000.f,96000.f,192000.f}) {
        for(float cutoff:{30.f,150.f,260.f,1200.f}) {
            const float c=arverb::detail::musicalWetLowCutCoeff(cutoff,fs);
            const double knee=cascadeAmplitude(c,cutoff,fs);
            check(c>0.f&&c<1.f&&std::abs(knee-.70710678118)<.0003,
                  "musical low-cut displayed frequency is actual -3dB knee");
            // At the extreme 8k/1200Hz setting the digital knee is near
            // Nyquist relative to a vocal cutoff; use its computed bound.
            const double quarterLimit=fs==8000.f&&cutoff==1200.f?.35:.18;
            check(cascadeAmplitude(c,cutoff*.25,fs)<quarterLimit &&
                  cascadeAmplitude(c,cutoff*2.0,fs)>knee,
                  "retain low-frequency rejection and monotonic response");
        }
    }
    // At the cutoff itself, compare real wet engine PCM with independent
    // legacy profile, removing its known 3x full-wet gain difference.
    // Identical tank and zero duck/modulation isolate the filter response.
    for(double fs:{44100.0,48000.0,96000.0}) for(int mode=0;mode<4;++mode) {
        constexpr float cutoff=150.f;
        const double legacy=bodyTone(mode,fs,cutoff,false);
        const double musical=bodyTone(mode,fs,cutoff,true);
        const double expected=.70710678118/cascadeAmplitude(
            arverb::detail::lowPassCoeff(cutoff,static_cast<float>(fs)),cutoff,fs);
        check(legacy>1.e-6&&musical>1.e-6,"measurable vocal body at cutoff");
        const double ratio=musical/(3.0*legacy);
        std::printf("Reverb-Sis body fs=%.0f mode=%d normalized=%.3f expected=%.3f\n",
                    fs,mode,ratio,expected);
        check(std::abs(ratio/expected-1.0)<.04,
              "actual musical wet body follows calibrated knee");
    }
    std::puts("PASS Reverb-Sis body calibration: discrete knee and actual 4-mode wet PCM");
    // These must use the exact gain law; with 36ms predelay, the first
    // sample after prepare is dry only, not phase-cancelled wet energy.
    for(float mix:{0.f,0.5f,1.f}) {
        arverb::Engine e;
        e.setParameter(arverb::Parameter::Mix,mix);
        e.setParameter(arverb::Parameter::PreDelayMs,60.f);
        e.prepare(48000.0);
        float l=0.5f,r=0.3f,a=0,b=0;
        e.process(&l,&r,&a,&b,1);
        const float expected=mix==0.f?1.f:mix==0.5f?0.70710678f:0.f;
        check(std::abs(a-0.5f*expected)<0.00005f,
              "50% Mix must retain -3dB dry, not old -6dB dip");
        check(std::abs(b-0.3f*expected)<0.00005f,
              "Mix gain matched L and R at wet onset");
    }
    check(shelfGain(10500.f,0.5f,48000.f)>
          shelfGain(250.f,0.5f,48000.f)+0.12,
          "wet air shelf lifts high frequency more than bass");
    check(std::abs(shelfGain(8000.f,0.f,48000.f)-1.0)<1e-8,
          "air shelf at zero lift exactly transparent");

    for(int mode=0;mode<4;++mode) {
        const double dry=render(mode,0.f,false);
        check(dry>0.07,"healthy stereo dry benchmark");
        double prev=render(mode,0.f,true);
        for(float mix:{0.25f,0.5f,0.75f,1.f}) {
            const double rms=render(mode,mix,true);
            std::printf("mode=%d mix=%.2f collapsed_mono_rms=%.6f dry=%.6f\n",
                        mode,mix,rms,dry);
            check(rms>0.014,"wet-heavy Mix should not go near silence in mono");
            check(rms<dry*3.4,"wet-heavy Mix must avoid excessive output gain");
            check(std::fabs(rms-prev)<dry*1.5,
                  "Mix sweep no extreme abrupt level jump");
            prev=rms;
        }
    }
    // Musical profile: actual mono-fold output, with nonzero ducking.
    // Full-wet profile retains the 3x gain law, calibrated low-cut
    // and independent high-diffusion texture. Cross-profile RMS is not
    // a pure scalar; preserve the measured level floor and headroom.
    // The exact live Mix sum is still independently tested below.
    for(int mode=0;mode<4;++mode) {
        const double oldWet=render(mode,1.f,true,false,0.f);
        const double newWet=render(mode,1.f,true,true,0.f);
        const double sung=render(mode,1.f,true,true,.22f);
        const double dry=render(mode,0.f,true,true,0.f);
        std::printf("Reverb-Sis mode=%d dry=%.6f oldWet=%.6f wet=%.6f ducked=%.6f\n",
                    mode,dry,oldWet,newWet,sung);
        check(newWet/oldWet>2.95&&newWet/oldWet<6.0,
              "full-wet return retains gain improvement and bounded vocal body");
        check(sung>newWet*.65,"normal duck cannot erase the wet return");
        check(sung>dry*.12,"audible wet-heavy mono fold with real duck");
        const double voiceDry=render(mode,0.f,true,true,.22f,true);
        const double voiceWet=render(mode,1.f,true,true,.22f,true);
        const double voiceLegacy=render(mode,1.f,true,false,.43f,true);
        std::printf("Reverb-Sis mode=%d harmonic RMS wet/dry=%.3f new/old=%.3f\n",
                    mode,voiceWet/voiceDry,voiceWet/voiceLegacy);
        check(voiceWet>voiceLegacy*1.7,"harmonic sustained source improves versus old ducked return");
        // Verified e00e96d1 baseline: .543/.882/.453/.339. Preserve
        // the .30 fixture regression floor across the spectral refinement;
        // this is NOT a universal loudness-match target.
        check(voiceWet>voiceDry*.30 && voiceWet<voiceDry*3.4,
              "harmonic sustained source must preserve measured wet energy in mono");
        // Width must change the side component only; neither mono playback
        // nor a stereo-to-mono downstream sink may lose the mid return.
        const double narrow=render(mode,1.f,true,true,.22f,true,0.f);
        const double wide=render(mode,1.f,true,true,.22f,true,1.6f);
        std::printf("Reverb-Sis mode=%d mono width0=%.6f width1.6=%.6f\n",
                    mode,narrow,wide);
        check(narrow>voiceDry*.30 && std::abs(wide-narrow)<voiceDry*1e-5,
              "width must preserve actual mono wet RMS at both endpoints");
        for(float mix:{.25f,.5f,.75f,1.f}) {
            const double rms=render(mode,mix,true,true,.22f);
            check(rms>dry*.12 && rms<dry*3.4,"musical Mix no severe sustained level collapse");
        }
    }
    // Exercise actual PCM during live Mix changes, not only freshly
    // prepared steady states. Independent pure-wet musical tank is the
    // reference (same calibrated cutoff, excitation, algorithm and Duck=0).
    // Normalize by its 1.5x endpoint wet gain; the exact dry/wet sum test
    // remains independent of the tank's spectral color. This
    // verifies the whole dry/wet sum, including no hidden dry at 100%.
    for(const double fs : {44100.0,48000.0,96000.0}) {
        for(int mode=0;mode<4;++mode) {
            arverb::Engine reference, musical;
            for(auto* engine : {&reference,&musical}) {
                engine->loadPreset(arverb::Preset::VocalPlate);
                engine->setAlgorithm(static_cast<arverb::Algorithm>(mode));
                engine->setParameter(arverb::Parameter::DuckAmount,0.f);
                engine->setParameter(arverb::Parameter::Mix,engine==&reference?1.f:.28f);
            }
            reference.prepare(fs,true);
            musical.prepare(fs,true);
            constexpr int n=128;
            std::array<float,n> l{},r{},a{},b{},c{},d{};
            const auto gain=[](float mix) {
                const double x=std::clamp(2.0*mix-1.0,0.0,1.0);
                return std::sin(1.5707963267948966*mix)*(1.0+0.5*x*x*(3.0-2.0*x));
            };
            const double alpha=1.0-std::exp(-1.0/(.025*fs));
            double dryGain=std::cos(1.5707963267948966*.28f),wetGain=gain(.28f);
            double dryTarget=dryGain,wetTarget=wetGain;
            const int stage=static_cast<int>(fs*.6/n);
            for(int block=0;block<4*stage;++block) {
                if(block%stage==0) {
                    const float mix=block==0?.28f:block==stage?.75f:block==2*stage?1.f:0.f;
                    musical.setParameter(arverb::Parameter::Mix,mix);
                    dryTarget=std::cos(1.5707963267948966*mix);
                    wetTarget=gain(mix);
                }
                for(int i=0;i<n;++i) {
                    const double time=(block*n+i)/fs;
                    // Independent stereo harmonic inputs with a common body.
                    l[i]=static_cast<float>(.16*std::sin(691.15*time)+.07*std::sin(2073.45*time));
                    r[i]=static_cast<float>(.14*std::sin(691.15*time)+.06*std::sin(2638.94*time+.7));
                }
                reference.process(l.data(),r.data(),a.data(),b.data(),n);
                musical.process(l.data(),r.data(),c.data(),d.data(),n);
                for(int i=0;i<n;++i) {
                    dryGain+=alpha*(dryTarget-dryGain);
                    wetGain+=alpha*(wetTarget-wetGain);
                    check(std::isfinite(c[i])&&std::isfinite(d[i]),"live Mix finite");
                    check(std::abs(c[i]-(dryGain*l[i]+wetGain*a[i]/1.5))<.0004 &&
                          std::abs(d[i]-(dryGain*r[i]+wetGain*b[i]/1.5))<.0004,
                          "live Mix gain law, no phase inversion or hidden dry");
                    if(block>=3*stage-4&&block<3*stage)
                        check(std::abs(c[i]-a[i])<.0004 &&
                              std::abs(d[i]-b[i])<.0004,
                              "settled full wet contains only calibrated wet");
                }
            }
        }
    }
    std::puts("PASS Reverb-Sis live Mix: all algorithms at 44.1/48/96 kHz");
    // P8: prepare() must prime coefficients, not defer expensive
    // initialization to the very first small buffer; with static targets,
    // samplewise and large-block engines must generate the same output.
    {
        arverb::Engine full, split;
        full.setAlgorithm(arverb::Algorithm::Plate);
        split.setAlgorithm(arverb::Algorithm::Plate);
        full.setParameter(arverb::Parameter::PreDelayMs,0.0f);
        split.setParameter(arverb::Parameter::PreDelayMs,0.0f);
        full.prepare(48000.0);
        split.prepare(48000.0);
        std::array<float,2048> il{},ir{},fl{},fr{},sl{},sr{};
        for(std::size_t i=0;i<il.size();++i) {
            il[i]=0.15f*std::sin(static_cast<float>(i)*0.037f);
            ir[i]=-0.12f*std::sin(static_cast<float>(i)*0.043f);
        }
        full.process(il.data(),ir.data(),fl.data(),fr.data(),il.size());
        for(std::size_t i=0;i<il.size();++i)
            split.process(&il[i],&ir[i],&sl[i],&sr[i],1);
        for(std::size_t i=0;i<il.size();++i)
            check(std::abs(fl[i]-sl[i])<1e-6f &&
                  std::abs(fr[i]-sr[i])<1e-6f,
                  "cold-start one-sample versus 2048-sample buffers diverged");
    }
    // HighCut should determine whether top air exists. No free-running
    // noise, dry boost, pseudo-shimmer or bypass of the user's dark cutoff.
    for(int mode : {0,1,3}) {
        const double highDark=wetTone(mode,9800.0f,4000.0f);
        const double highOpen=wetTone(mode,9800.0f,14500.0f);
        const double lowDark=wetTone(mode,500.0f,4000.0f);
        const double lowOpen=wetTone(mode,500.0f,14500.0f);
        check(highDark>1e-8 && lowDark>1e-8, "measurable wet frequency probe");
        const double highRatio=highOpen/highDark;
        const double lowRatio=lowOpen/lowDark;
        std::printf("P8 mode=%d wet air highRatio=%.3f lowRatio=%.3f\\n",
                    mode,highRatio,lowRatio);
        check(highRatio>lowRatio*1.12,
              "brightening open HighCut must favor top air over body");
        check(highOpen<2.5, "wet top-air output must remain bounded");
    }
    std::puts("PASS P8: equal-power Mix, cold-block invariance, wet top-air selectivity");
}
