// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/dynamic_eq/DynamicEqEditorModel.h"
#include "../engine/builtin_fx/dynamic_eq/DynamicEqResponse.h"
#include "../src/MixerLedMeterPolicy.h"
#include <chrono>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
using namespace armix::builtin_fx::dynamic_eq;
#define CHECK(c) do{if(!(c)){std::fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#c);std::abort();}}while(false)
static std::atomic<bool> audit{false};
static std::atomic<unsigned> allocations{0};
void* operator new(std::size_t n) {
    if(audit.load(std::memory_order_relaxed))++allocations;
    if(void* p=std::malloc(n?n:1))return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept {std::free(p);}
void operator delete[](void* p) noexcept {std::free(p);}
void operator delete(void* p,std::size_t) noexcept {std::free(p);}
void operator delete[](void* p,std::size_t) noexcept {std::free(p);}
static void apply(Core& c,std::size_t n,const Band& b) {
    PreparedBand p;CHECK(Core::prepareBand(n,b,c.sampleRate(),p));CHECK(c.apply(p));
}
static constexpr std::size_t N=48000;
static double tone(Core& c,double freq,double amp=0.1,double scFreq=0.) {
    constexpr std::size_t block=127;
    std::array<float,block> l{},r{},sl{},sr{};
    double dry=0.,wet=0.;
    for(std::size_t start=0;start<N;start+=block){
        const auto n=std::min(block,N-start);
        for(std::size_t j=0;j<n;++j){
            const double t=static_cast<double>(start+j)/c.sampleRate();
            l[j]=static_cast<float>(amp*std::sin(2.*pi*freq*t));r[j]=0.;
            sl[j]=sr[j]=static_cast<float>(.3*std::sin(2.*pi*scFreq*t));
            if(start+j>N/2)dry+=double(l[j])*l[j];
        }
        c.processStereo(l.data(),r.data(),n,sl.data(),sr.data());
        for(std::size_t j=0;j<n;++j){
            CHECK(std::isfinite(l[j]));CHECK(r[j]==0.f);
            if(start+j>N/2)wet+=double(l[j])*l[j];
        }
    }
    return 10.*std::log10(wet/dry);
}
// M2: compare frozen-time complex graph response with actual PCM, and
// verify center gain against an independent analog bell reference.
static void responseQualification(){
    Core c;
    double worst=0.;
    for(double rate:{44100.,48000.,96000.,192000.}){
        for(auto shape:{Shape::bell,Shape::lowShelf,Shape::highShelf,Shape::highPass,Shape::lowPass,Shape::notch}){
            CHECK(c.prepare(rate));
            Band b;b.enabled=true;b.shape=shape;b.frequency=2000.;b.gain=6.;b.q=.70710678;
            apply(c,0,b);
            for(double f:{500.,1000.,3000.,6000.,12000.}){
                const double pcm=tone(c,f);
                const double err=std::abs(pcm-responseDb(c.snapshot(),f));
                worst=std::max(worst,err);CHECK(err<.12);
            }
            if(shape==Shape::bell)CHECK(std::abs(tone(c,2000.)-6.)<.08);
            if(shape==Shape::lowShelf||shape==Shape::highShelf)
                CHECK(std::abs(tone(c,2000.)-3.)<.08);
        }
    }
    // Two opposite gain bands at the same center cancel at center.
    CHECK(c.prepare(48000.));Band b;b.enabled=true;b.gain=12.;apply(c,0,b);
    b.gain=-12.;apply(c,1,b);CHECK(std::abs(tone(c,1000.))<.03);
    CHECK(std::abs(responseDb(c.snapshot(),1000.))<.03);
    std::printf("M2 frozen-response max PCM error: %.4f dB\n",worst);
}
static void dynamicsQualification(){
    Core c;CHECK(c.prepare(48000.));
    Band b;b.enabled=b.dynamicsEnabled=true;b.frequency=40.;b.q=1.;
    b.range=-12.;b.threshold=-18.;b.attackMs=.1;b.releaseMs=5.;apply(c,0,b);
    std::array<float,16> l{},r{};
    double minDb=100.,maxDb=-100.,fundRe=0.,fundIm=0.,thirdRe=0.,thirdIm=0.;
    for(unsigned block=0;block<3000;++block){
        for(unsigned j=0;j<l.size();++j){
            const double t=2.*pi*40.*(block*l.size()+j)/48000.;
            l[j]=static_cast<float>(.2*std::sin(t));r[j]=-l[j];
        }
        c.processStereo(l.data(),r.data(),l.size());
        if(block>=1500){
            const auto db=c.snapshot().bands[0].dynamicDb;
            minDb=std::min(minDb,db);maxDb=std::max(maxDb,db);
            for(unsigned j=0;j<l.size();++j){
                const double t=2.*pi*40.*(block*l.size()+j)/48000.;
                CHECK(std::abs(l[j]+r[j])<1.e-6f);
                fundRe+=l[j]*std::cos(t);fundIm+=l[j]*std::sin(t);
                thirdRe+=l[j]*std::cos(3.*t);thirdIm+=l[j]*std::sin(3.*t);
            }
        }
    }
    const double ripple=maxDb-minDb;
    const double harmonic=20.*std::log10(std::hypot(thirdRe,thirdIm)/std::hypot(fundRe,fundIm));
    std::printf("M2 40 Hz fast dynamics: ripple %.4f dB, H3 %.2f dBc\n",ripple,harmonic);
    CHECK(ripple<.20);CHECK(harmonic< -44.);
    // Step external detector independently of program PCM: gain reaches
    // its signed range and recovers with the selected release, not a gate.
    CHECK(c.prepare(48000.));b.frequency=1000.;b.detector=Detector::external;
    b.threshold=-30.;b.attackMs=12.;b.releaseMs=140.;apply(c,0,b);
    std::array<float,48> a{},z{},sc{};
    double after20=0.,after100=0.,release140=0.;
    for(unsigned ms=0;ms<500;++ms){
        for(unsigned j=0;j<a.size();++j){
            a[j]=static_cast<float>(.05*std::sin(2.*pi*1000.*j/48000.));z[j]=0.;
            sc[j]=static_cast<float>(.5*std::sin(2.*pi*1000.*j/48000.));
        }
        if(ms<100)c.processStereo(a.data(),z.data(),a.size(),sc.data(),sc.data());
        else c.processStereo(a.data(),z.data(),a.size());
        const auto s=c.snapshot();
        if(ms==19)after20=s.bands[0].dynamicDb;
        if(ms==99)after100=s.bands[0].dynamicDb;
        if(ms==239)release140=s.bands[0].dynamicDb;
        if(ms>=100)CHECK(!s.externalAvailable);
    }
    std::printf("M2 step ballistics: 20ms %.3f dB, 100ms %.3f dB, release140ms %.3f dB\n",after20,after100,release140);
    CHECK(after20<-7.&&after20>-12.);CHECK(after100<-11.9);
    CHECK(release140<-3.5&&release140>-5.5);
    // Silence and re-acquisition never create DC, NaN or stereo bleed.
    CHECK(c.prepare(48000.));b.detector=Detector::internal;apply(c,0,b);
    for(unsigned i=0;i<10000;++i){a.fill(0.f);z.fill(0.f);
        c.processStereo(a.data(),z.data(),a.size());
        for(float v:a)CHECK(v==0.f);
        for(float v:z)CHECK(v==0.f);
    }
    CHECK(c.snapshot().bands[0].dynamicDb==0.);
}
static void cpuQualification(){
    using clock=std::chrono::steady_clock;
    constexpr std::size_t n=128, blocks=800;
    std::array<float,n> inL{},inR{},l{},r{};
    std::array<double,blocks> timing{};
    for(double rate:{48000.,96000.}){
        for(unsigned count:{0u,6u,24u}){
            for(bool dynamic:{false,true}){
                if(!count&&dynamic)continue;
                Core c;CHECK(c.prepare(rate));
                for(unsigned i=0;i<count;++i){
                    Band b;b.enabled=true;b.dynamicsEnabled=dynamic;
                    b.frequency=60.*std::pow(200.,static_cast<double>(i)/std::max(1u,count-1));
                    b.gain=i%2?2.:-2.;b.range=-6.;b.threshold=-30.;apply(c,i,b);
                }
                for(unsigned j=0;j<n;++j){
                    inL[j]=static_cast<float>(.16*std::sin(j*.17)+.06*std::sin(j*.63));
                    inR[j]=static_cast<float>(.13*std::sin(j*.11)+.08*std::sin(j*.81));
                }
                for(unsigned i=0;i<64;++i){l=inL;r=inR;c.processStereo(l.data(),r.data(),n);}
                double sum=0.,checksum=0.;
                for(std::size_t i=0;i<blocks;++i){
                    l=inL;r=inR;const auto t=clock::now();
                    c.processStereo(l.data(),r.data(),n);
                    timing[i]=std::chrono::duration<double,std::micro>(clock::now()-t).count();
                    sum+=timing[i];checksum+=l[i%n]+r[i%n];
                }
                std::sort(timing.begin(),timing.end());
                const double budget=1.e6*n/rate;
                CHECK(std::isfinite(checksum));
                // Shared CI timing is evidence, not a hardware admission gate.
                std::printf("M2 CPU %.0fHz %2u bands %-7s mean %.3fus p99 %.3fus max %.3fus budget %.1fus mean_load %.3f%% p99_load %.3f%% checksum %.6f\n",
                    rate,count,dynamic?"dynamic":"static",sum/blocks,timing[blocks*99/100],timing.back(),budget,100.*sum/blocks/budget,100.*timing[blocks*99/100]/budget,checksum);
            }
        }
    }
}

static void editorQualification(){
    Session s;CHECK(s.prepare(48000.));EditorModel vm(s);vm.open();
    std::array<float,128> l{},r{};std::size_t cursor=0;
    auto advance=[&](int blocks){
        for(int b=0;b<blocks;++b){
            vm.refresh();
            for(std::size_t j=0;j<l.size();++j){l[j]=float(.25*std::sin(2.*pi*32.*(cursor++)/spectrumSize));r[j]=-l[j];}
            audit=true;s.processStereo(l.data(),r.data(),l.size());audit=false;
        }
        vm.refresh();
    };
    advance(16);CHECK(vm.ready());
    CHECK(vm.add(750.,6.)==0);CHECK(vm.pending(0));advance(16);
    CHECK(!vm.pending(0)&&vm.snapshot().bands[0].settings.present);
    CHECK(std::abs(responseDb(vm.snapshot(),750.)-6.)<.1);
    vm.beginGesture();CHECK(vm.move(1000.,3.));CHECK(vm.set(EditorModel::Param::q,2.));vm.endGesture();
    advance(16);CHECK(vm.band(0).frequency==1000.&&vm.band(0).q==2.);
    vm.undo();advance(16);CHECK(vm.band(0).frequency==750.&&vm.band(0).gain==6.);
    vm.redo();advance(16);CHECK(vm.band(0).frequency==1000.);
    CHECK(vm.toggleDynamics());advance(16);CHECK(vm.band(0).dynamicsEnabled);
    CHECK(vm.toggleBand());advance(16);CHECK(!vm.band(0).enabled&&vm.band(0).present&&vm.band(0).dynamicsEnabled);
    CHECK(vm.toggleBand());CHECK(vm.toggleDynamics());advance(16);
    CHECK(vm.band(0).enabled&&!vm.band(0).dynamicsEnabled);
    vm.copyToOther();vm.swapAB();advance(16);CHECK(vm.band(0).gain==3.);
    vm.toggleFx();advance(16);CHECK(!vm.snapshot().fxEnabled);
    CHECK(vm.remove());advance(16);CHECK(!vm.band(0).present);
    SpectrumFrame f;CHECK(vm.readSpectrum(f));
    SpectrumComputer computer;Spectrum sp;computer.compute(f,sp);
    const auto bin=std::max_element(sp.pre.begin(),sp.pre.end())-sp.pre.begin();
    CHECK(bin==32);CHECK(std::abs(sp.pre[32]-20.*std::log10(.25))<.1);
    CHECK(sp.peak[0]>.24f&&sp.peak[1]>.24f);
    vm.close();advance(20);CHECK(!vm.readSpectrum(f));
    vm.open();CHECK(!vm.readSpectrum(f));advance(20);CHECK(vm.readSpectrum(f));
    CHECK(allocations==0);
    std::puts("Dynamic EQ M3: accepted/pending gesture, bypass, undo/redo, A/B, lifecycle, stereo spectrum, no callback allocation PASS");
}

static void closeAuditionQualification(){
    Session s;CHECK(s.prepare(48000.));EditorModel vm(s);vm.open();
    CHECK(vm.add(1000.,6.)==0);vm.toggleSolo();vm.toggleDelta();
    CHECK(s.desired().monitor.solo==0&&s.desired().monitor.delta);
    // Saturated queue must retain the final safe intent on close.
    auto b=s.desired().bands[0];
    for(int i=0;i<64;++i){b.gain=double(i%18);CHECK(s.submitBand(0,b));s.flush();}
    vm.close();CHECK(s.desired().monitor.solo==-1&&!s.desired().monitor.delta);
    CHECK(!s.quiescent());s.consume();s.flush();s.consume();CHECK(s.quiescent());
    vm.open();CHECK(vm.band(0).gain==9.);CHECK(vm.rate()==48000.);vm.close();
    std::puts("Dynamic EQ M4: close audition release, saturated drain, reopen intent PASS");
}
static void monitorQualification(){
    Core c;CHECK(c.prepare(48000.));PreparedMonitor p;
    MonitorSettings m;m.outputDb=6.;
    CHECK(Core::prepareMonitor(m,p));c.applyMonitor(p);
    CHECK(std::abs(tone(c,1000.)-6.)<.08);
    Band b;b.enabled=true;b.frequency=1000.;b.gain=6.;apply(c,0,b);
    m={};m.amount=.5;CHECK(Core::prepareMonitor(m,p));c.applyMonitor(p);
    const double expected=20.*std::log10(.5+.5*std::pow(10.,.3));
    CHECK(std::abs(tone(c,1000.)-expected)<.08);
    CHECK(std::abs(responseDb(c.snapshot(),1000.)-expected)<.08);
    m.amount=1.;m.delta=true;CHECK(Core::prepareMonitor(m,p));c.applyMonitor(p);
    CHECK(std::abs(tone(c,1000.)-20.*std::log10(std::pow(10.,.3)-1.))<.08);
    m.delta=false;m.solo=0;CHECK(Core::prepareMonitor(m,p));c.applyMonitor(p);
    CHECK(std::abs(tone(c,1000.))<.08);CHECK(tone(c,100.)< -15.);
    CHECK(std::abs(responseDb(c.snapshot(),100.)-tone(c,100.))<.08);
    c.setFxEnabled(false);CHECK(std::abs(tone(c,1000.))<.01);
    std::puts("Dynamic EQ M3: monitor PCM amount, trim, delta, solo, bypass and response PASS");
}
static void stateQualification(){
    Session s;CHECK(s.prepare(48000.));ProgramState p;
    p.bands[0].present=true;p.bands[0].gain=3.;
    p.bands[1].present=p.bands[1].enabled=true;p.bands[1].dynamicsEnabled=true;
    p.bands[1].frequency=770.;p.monitor.amount=.75;p.monitor.outputDb=-2.;
    p.monitor.delta=true;p.monitor.solo=1;
    const auto wire=StateCodec::encode(p);ProgramState restored;
    CHECK(StateCodec::decode(wire.data(),wire.size(),48000.,restored));
    CHECK(restored.bands[0].present&&!restored.bands[0].enabled);
    CHECK(!restored.monitor.delta&&restored.monitor.solo==-1);
    CHECK(s.restoreUnpublished(restored));CHECK(s.quiescent());
    auto bad=wire;bad[8]=7;CHECK(!StateCodec::decode(bad.data(),bad.size(),48000.,restored));
    CHECK(!StateCodec::decode(wire.data(),wire.size()-1,48000.,restored));
    auto b=s.desired().bands[1];
    for(int i=0;i<80;++i){b.gain=double(i%18);CHECK(s.submitBand(1,b));s.flush();}
    CHECK(!s.quiescent());CHECK(s.hasUnqueued());
    s.consume();CHECK(!s.quiescent());s.flush();s.consume();CHECK(s.quiescent());
    CHECK(s.desired().bands[1].gain==7.);
    const auto saved=StateCodec::encode(s.desired());CHECK(StateCodec::decode(saved.data(),saved.size(),96000.,restored));
    CHECK(restored.bands[1].frequency==770.&&restored.monitor.amount==.75);
    std::puts("Dynamic EQ: DEQ1 state, invalid recall, saturated close/drain, ACK and rate migration PASS");
}
// Independent cookbook biquad, not the engine's SVF or response helper.
static double referenceBell(double rate,double centre,double gain,double q,double hz){
    const double w=2.*pi*centre/rate,A=std::pow(10.,gain/40.);
    const double alpha=std::sin(w)/(2.*q),b1=-2.*std::cos(w);
    const auto z=std::polar(1.,-2.*pi*hz/rate);
    return 20.*std::log10(std::abs(((1.+alpha*A)+b1*z+(1.-alpha*A)*z*z)/
                                   ((1.+alpha/A)+b1*z+(1.-alpha/A)*z*z)));
}
static void independentBellQualification(){
    Core c;double worst=0.;
    for(double rate:{44100.,48000.,96000.,192000.})
        for(double centre:{200.,2000.})
            for(double gain:{-12.,12.})
                for(double q:{.5,4.}){
                    CHECK(c.prepare(rate));Band b;b.enabled=true;b.frequency=centre;b.gain=gain;b.q=q;apply(c,0,b);
                    for(double f:{centre*.5,centre,std::min(centre*1.3,rate*.44)}){
                        const double error=std::abs(tone(c,f)-referenceBell(rate,centre,gain,q,f));
                        worst=std::max(worst,error);CHECK(error<.08);
                    }
                }
    std::printf("M5 independent digital bell PCM max error: %.4f dB\n",worst);
}
// Independent analog prototype (no SVF / fitted coefficient helper).
static double analogBell(double centre,double gain,double q,double hz){
    const double a=std::pow(10.,gain/40.),r=hz/centre,v=1.-r*r;
    return 10.*std::log10((v*v+std::pow(r*a/q,2))/(v*v+std::pow(r/(a*q),2)));
}
static void matchedBellQualification(){
    Core c;double old2=0.,new2=0.,worstCentre=0.,worstGraph=0.;
    for(double rate:{44100.,48000.,96000.})
        for(double ratio:{.16,.29,.42}){
            const double centre=std::min(rate*ratio,24000.);
            for(double gain:{-12.,12.})for(double q:{.5,1.,4.}){
                CHECK(c.prepare(rate));Band b;b.enabled=true;b.frequency=centre;b.gain=gain;b.q=q;apply(c,0,b);
                for(double hz:{centre*.55,centre,std::min(centre*1.3,rate*.44),rate*.46}){
                    const double target=analogBell(centre,gain,q,hz);
                    const double pcm=tone(c,hz),old=referenceBell(rate,centre,gain,q,hz);
                    old2+=(old-target)*(old-target);new2+=(pcm-target)*(pcm-target);
                    const double graph=std::abs(pcm-responseDb(c.snapshot(),hz));
                    worstGraph=std::max(worstGraph,graph);CHECK(graph<.10);
                    if(hz==centre){worstCentre=std::max(worstCentre,std::abs(pcm-gain));CHECK(std::abs(pcm-gain)<.08);}
                }
            }
        }
    CHECK(new2<old2*.20);
    // Verify bounded design, centre precision and boost/cut reciprocity
    // including the low-frequency blend interval and extreme supported Q.
    double worstReciprocal=0.;
    for(double ratio:{.0625,.07,.09,.12,.16,.29,.42,.45})
        for(double q:{.2,.5,1.,4.,20.})for(double gain:{.001,6.,18.,36.}){
            Band b;b.enabled=true;b.frequency=48000.*ratio;b.q=q;
            b.gain=gain;auto plus=nominalBand(b,48000.);
            b.gain=-gain;auto minus=nominalBand(b,48000.);
            for(double hz:{100.,b.frequency*.7,b.frequency,std::min(b.frequency*1.25,23999.),24000.}){
                const double up=20.*std::log10(std::abs(bandResponse(plus,48000.,hz)));
                const double down=20.*std::log10(std::abs(bandResponse(minus,48000.,hz)));
                CHECK(std::isfinite(up)&&std::isfinite(down));
                worstReciprocal=std::max(worstReciprocal,std::abs(up+down));CHECK(std::abs(up+down)<.001);
                if(hz==b.frequency)CHECK(std::abs(up-gain)<.001);
            }
        }
    std::printf("M5 matched bell analog RMS error ratio %.4f; centre %.4f dB; graph %.4f dB; reciprocal %.6f dB\n",
                std::sqrt(new2/old2),worstCentre,worstGraph,worstReciprocal);
    // HF dynamic modulation: sign crossing and block-invariant PCM,
    // bounded finite output, same stereo coherence and zero allocations.
    Core a,b;CHECK(a.prepare(48000.)&&b.prepare(48000.));
    Band settings;settings.enabled=settings.dynamicsEnabled=true;
    settings.frequency=14000.;settings.q=1.;settings.gain=6.;settings.range=-12.;
    settings.threshold=-30.;settings.attackMs=2.;settings.releaseMs=35.;
    apply(a,0,settings);apply(b,0,settings);
    std::array<float,256> l{},r{},ll{},rr{};
    double phase=0.;double minGain=100.,maxGain=-100.;
    for(unsigned block=0;block<600;++block){
        const double amp=(block/60)%2?.35:.002;
        for(std::size_t i=0;i<l.size();++i){
            phase+=2.*pi*14000./48000.;
            l[i]=float(amp*std::sin(phase));r[i]=-l[i];
        }
        ll=l;rr=r;audit=true;
        a.processStereo(l.data(),r.data(),l.size());
        for(std::size_t i=0;i<ll.size();i+=37)b.processStereo(ll.data()+i,rr.data()+i,std::min<std::size_t>(37,ll.size()-i));
        audit=false;CHECK(l==ll&&r==rr);
        for(std::size_t i=0;i<l.size();++i)CHECK(std::isfinite(l[i])&&std::abs(l[i])<2.f&&l[i]==-r[i]);
        const auto dyn=a.snapshot().bands[0].dynamicDb;
        minGain=std::min(minGain,dyn);maxGain=std::max(maxGain,dyn);
    }
    CHECK(minGain<-11.&&maxGain>-.2&&allocations==0);
    std::puts("M5 matched HF dynamics: sign-crossing, stereo coherence, block invariance, bounded PCM and no allocation PASS");
}
static void spectrumDisplayQualification(){
    Spectrum s;s.rate=44100.;s.pre.fill(-60.f);s.post.fill(-30.f);
    SpectrumDisplay d;d.update(s,1./30.);
    CHECK(d.count>300&&d.count<=SpectrumDisplay::points);
    for(std::size_t i=0;i<d.count;++i){CHECK(std::abs(d.pre[i]+60.f)<.01f);CHECK(std::abs(d.post[i]+30.f)<.01f);}
    s.pre.fill(-20.f);s.post.fill(-80.f);d.update(s,1./30.);
    CHECK(d.pre[100]>-60.f&&d.pre[100]<-20.f);CHECK(d.post[100]<-30.f&&d.post[100]>-80.f);
    const auto rise=d.pre[100],fall=d.post[100];d.update(s,1./30.);
    CHECK(d.pre[100]>rise&&d.post[100]<fall);
    d.reset();d.update(s,1./30.);CHECK(std::abs(d.pre[100]+20.f)<.01f);
    // Isolated peak: bounded power interpolation/smoothing, no invented overshoot.
    s.pre.fill(-100.f);s.pre[64]=-12.f;d.reset();d.update(s,1./30.);
    const auto peak=*std::max_element(d.pre.begin(),d.pre.begin()+d.count);
    CHECK(peak<=-11.99f&&peak>-45.f);CHECK(s.pre[64]==-12.f);
    s.pre.fill(-100.f);s.pre[900]=-12.f;d.reset();d.update(s,1./30.);
    const auto hf=*std::max_element(d.pre.begin(),d.pre.begin()+d.count);
    CHECK(hf>-23.f&&hf<=-11.99f);CHECK(s.pre[900]==-12.f);
    s.rate=8000.;d.update(s,1./30.);CHECK(d.count<300);CHECK(d.count>100);
    std::puts("M5 analyzer display: calibrated raw trace, bounded log-power smoothing, attack/release, Nyquist/reset PASS");
}
static void fullStreamMeterQualification(){
    AnalyzerTap tap;tap.enable(true);tap.spectrumEnabled(false);
    std::array<float,4096> l{},r{};l[4095]=.83f;r[3500]=-.72f;
    audit=true;tap.before(l.data(),r.data(),l.size(),48000.);tap.after(l.data(),r.data());audit=false;
    MeterFrame m;CHECK(tap.latestMeter(m));CHECK(m.peak[0]==.83f&&m.peak[1]==.72f);
    SpectrumFrame f;CHECK(!tap.latest(f));
    l.fill(.1f);r.fill(.2f);
    for(int i=0;i<4;++i){tap.before(l.data(),r.data(),l.size(),48000.);tap.after(l.data(),r.data());}
    l.back()=.99f;tap.before(l.data(),r.data(),l.size(),48000.);tap.after(l.data(),r.data());
    CHECK(tap.latestMeter(m));CHECK(m.peak[0]==.1f);
    l.back()=.1f;tap.before(l.data(),r.data(),l.size(),48000.);tap.after(l.data(),r.data());
    CHECK(tap.latestMeter(m));CHECK(m.peak[0]==.99f);
    tap.enable(false);tap.before(l.data(),r.data(),l.size(),48000.);tap.after(l.data(),r.data());
    CHECK(!tap.latestMeter(m));tap.enable(true);CHECK(!tap.latestMeter(m));
    CHECK(allocations==0);
    std::puts("Dynamic EQ FIELD meter: full-block peak, queue pressure, hidden generation, spectrum OFF PASS");
}
static void mixerMeterVisualPolicy(){
    using namespace armix::ui::meter;
    static_assert(cellHeight==2*cellWidth&&pitch==14&&laneWidth==10&&inset==2);
    CHECK(steps(-120,30)==0&&steps(-60,30)==0&&steps(-59.1f,30)==0);
    CHECK(steps(-59,30)==1&&steps(-30,30)==15&&steps(0,30)==30&&steps(6,30)==30);
    CHECK(steps(std::numeric_limits<float>::quiet_NaN(),30)==0);
    LaneState lane;CHECK(lane.update(-30,0,30)&&lane.lit==15&&lane.peak==15&&lane.markerRow(30)==15);
    CHECK(lane.update(-60,100,30)&&lane.lit==0&&lane.peak==15);
    CHECK(!lane.update(-60,850,30)&&lane.peak==15);
    CHECK(!lane.update(-60,969,30)&&lane.peak==15);
    CHECK(lane.update(-60,970,30)&&lane.peak==14);
    CHECK(lane.update(-60,1210,30)&&lane.peak==12);
    CHECK(lane.update(0,1220,30)&&lane.lit==30&&lane.markerRow(30)==29);
    CHECK(lane.update(-60,10000,30)&&lane.peak==0&&lane.markerRow(30)==-1);
    LaneState mailbox;CHECK(mailbox.observe(true,-20,10,30)&&mailbox.lit==20);
    CHECK(!mailbox.observe(false,-120,43,30)&&mailbox.lit==20);
    CHECK(mailbox.observe(false,-120,111,30)&&mailbox.lit==0&&mailbox.peak==20);
    CHECK(!mailbox.observe(true,-120,120,30)&&mailbox.lit==0);
}
int main(){
    mixerMeterVisualPolicy();
    static_assert(Core::addedLatencySamples==0);
    Core c;CHECK(!c.prepare(0.));CHECK(c.prepare(48000.));
    std::array<float,256> l{},r{};l[0]=.25f;r[1]=-.5f;
    auto dl=l,dr=r;c.processStereo(l.data(),r.data(),l.size());CHECK(l==dl&&r==dr);
    Band b;b.enabled=true;b.frequency=1000.;b.gain=6.;
    PreparedBand invalid;auto bad=b;bad.q=std::numeric_limits<double>::quiet_NaN();
    CHECK(!Core::prepareBand(0,bad,48000.,invalid));CHECK(!c.apply(invalid));
    apply(c,0,b);CHECK(std::abs(tone(c,1000.)-6.)<.08);
    CHECK(std::abs(tone(c,100.) )<.3);
    b.gain=0.;b.dynamicsEnabled=true;b.range=-9.;b.threshold=-30.;
    apply(c,0,b);CHECK(tone(c,1000.,.3)<-8.5);CHECK(c.snapshot().bands[0].dynamicDb<-8.5);
    CHECK(std::abs(tone(c,1000.,.005))<.15);
    CHECK(std::abs(tone(c,100.,.1))<.3);
    b.detector=Detector::external;apply(c,0,b);
    CHECK(tone(c,1000.,.01,1000.)<-8.5);
    CHECK(std::abs(tone(c,1000.,.01,20.))<.2);
    b.gain=4.;b.dynamicsEnabled=false;apply(c,0,b);
    CHECK(std::abs(tone(c,1000.)-4.)<.08);
    b.dynamicsEnabled=true;b.enabled=false;apply(c,0,b);
    CHECK(std::abs(tone(c,1000.))<.001);
    CHECK(c.snapshot().bands[0].settings.dynamicsEnabled);
    l=dl;r=dr;c.processStereo(l.data(),r.data(),l.size());CHECK(l==dl&&r==dr);
    // Positive range is expansion/boost, not a sign-inverted cut.
    CHECK(c.prepare(48000.));b={};b.enabled=true;b.dynamicsEnabled=true;
    b.range=9.;b.threshold=-30.;
    apply(c,0,b);CHECK(tone(c,1000.,.3)>8.5);
    // Shelf asymptotes and center; cut/notch response.
    for(auto shape:{Shape::lowShelf,Shape::highShelf,Shape::highPass,Shape::lowPass,Shape::notch}){
        CHECK(c.prepare(48000.));b={};b.enabled=true;b.shape=shape;b.frequency=1000.;b.q=.70710678;b.gain=6.;
        apply(c,0,b);
        if(shape==Shape::lowShelf){CHECK(tone(c,30.)>5.9);CHECK(std::abs(tone(c,12000.))<.1);}
        if(shape==Shape::highShelf){CHECK(tone(c,12000.)>5.9);CHECK(std::abs(tone(c,30.))<.1);}
        if(shape==Shape::highPass)CHECK(tone(c,100.)<-35.);
        if(shape==Shape::lowPass)CHECK(tone(c,10000.)<-35.);
        if(shape==Shape::notch)CHECK(tone(c,1000.)<-50.);
    }
    // Zero delay: impulse has nonzero first sample after the wet fade.
    CHECK(c.prepare(48000.));b={};b.enabled=true;b.gain=6.;apply(c,0,b);
    l.fill(0);r.fill(0);c.processStereo(l.data(),r.data(),l.size());
    l[0]=.25f;c.processStereo(l.data(),r.data(),l.size());CHECK(std::abs(l[0])>.1f);
    c.setFxEnabled(false);l.fill(0);r.fill(0);c.processStereo(l.data(),r.data(),l.size());
    l=dl;r=dr;c.processStereo(l.data(),r.data(),l.size());CHECK(l==dl&&r==dr);
    // Fixed scheduler is independent of caller block size.
    Core x,y;CHECK(x.prepare(48000.)&&y.prepare(48000.));b.dynamicsEnabled=true;b.range=-5.;
    apply(x,0,b);apply(y,0,b);
    std::array<float,1024> xl{},xr{},yl{},yr{};
    for(std::size_t i=0;i<xl.size();++i)xl[i]=xr[i]=yl[i]=yr[i]=static_cast<float>(.2*std::sin(i*.13));
    x.processStereo(xl.data(),xr.data(),xl.size());
    for(std::size_t i=0;i<yl.size();i+=37)y.processStereo(yl.data()+i,yr.data()+i,std::min<std::size_t>(37,yl.size()-i));
    CHECK(xl==yl&&xr==yr);
    // Bounded extreme edits, sample-rate sweep and no callback allocations.
    for(double rate:{8000.,44100.,48000.,96000.,192000.,384000.}){
        CHECK(c.prepare(rate));
        for(unsigned iter=0;iter<64;++iter){
            for(std::size_t j=0;j<bandCount;++j){
                b={};b.enabled=(iter%7!=0);b.dynamicsEnabled=true;
                b.frequency=iter%2?10.+j*13.:24000.-j*50.;
                b.q=iter%2?.2:20.;b.gain=iter%2?18.:-18.;b.range=iter%2?-18.:18.;
                b.shape=static_cast<Shape>(j%6);
                PreparedBand p;CHECK(Core::prepareBand(j,b,rate,p));
                audit=true;const bool ok=c.apply(p);audit=false;CHECK(ok);
            }
            l.fill(.001f);r.fill(-.001f);
            audit=true;c.processStereo(l.data(),r.data(),1+iter%l.size());audit=false;
            for(float v:l)CHECK(std::isfinite(v));
            for(float v:r)CHECK(std::isfinite(v));
        }
    }
    // Deliberately pathological coincident 24-band boost, up to +864 dB
    // theoretical center gain. No nonfinite PCM or cross-channel contamination.
    CHECK(c.prepare(48000.));b={};b.enabled=true;b.dynamicsEnabled=true;
    b.gain=18.;b.range=18.;b.threshold=-60.;b.attackMs=1.;
    for(std::size_t j=0;j<bandCount;++j)apply(c,j,b);
    for(unsigned block=0;block<192;++block){
        for(std::size_t j=0;j<l.size();++j){
            l[j]=static_cast<float>(.3*std::sin(2.*pi*1000.*(block*l.size()+j)/48000.));
            r[j]=0.;
        }
        audit=true;c.processStereo(l.data(),r.data(),l.size());audit=false;
        for(float v:l)CHECK(std::isfinite(v)&&std::abs(v)<=1.e6f);
        for(float v:r)CHECK(v==0.f);
    }
    c.setFxEnabled(false);
    l.fill(0);r.fill(0);c.processStereo(l.data(),r.data(),l.size());
    l=dl;r=dr;c.processStereo(l.data(),r.data(),l.size());CHECK(l==dl&&r==dr);
    Session s;CHECK(s.prepare(48000.));s.setTelemetryEnabled(true);
    b={};b.enabled=true;b.gain=3.;
    for(unsigned j=0;j<100;++j){b.gain=3.+j*.01;CHECK(s.submitBand(0,b));}
    s.flush();
    l.fill(0);r.fill(0);
    for(unsigned j=0;j<8;++j){audit=true;s.processStereo(l.data(),r.data(),l.size());audit=false;}
    Session::Readback rd;CHECK(s.readLatest(rd));
    CHECK(rd.accepted[0]==100&&std::abs(rd.state.bands[0].settings.gain-3.99)<1.e-10);
    CHECK(allocations==0);
    responseQualification();dynamicsQualification();cpuQualification();editorQualification();monitorQualification();closeAuditionQualification();stateQualification();fullStreamMeterQualification();independentBellQualification();matchedBellQualification();spectrumDisplayQualification();
    std::puts("Dynamic EQ M2: frozen response, LF ripple/H3, step ballistics, silence, stereo link, CPU evidence PASS");
    std::puts("Dynamic EQ M1: response, selectivity, sidechain, bypass, block invariance, rate/edit stress, coalescing and allocation audit PASS");
}
