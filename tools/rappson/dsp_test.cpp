// SPDX-License-Identifier: AGPL-3.0-only
#include "dsp/Engine.h"
#include "MeterMailbox.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>
#include <numeric>
#include <new>

// Instrument ordinary C++ heap allocation on the audio-owner thread.
// The DSP source also contains no direct malloc or over-aligned allocation.
static thread_local bool trackAudioAllocations=false;
static thread_local unsigned audioAllocations=0;
#if defined(__GNUC__) || defined(__clang__)
#define RAPPSON_NOINLINE __attribute__((noinline))
#elif defined(_MSC_VER)
#define RAPPSON_NOINLINE __declspec(noinline)
#else
#define RAPPSON_NOINLINE
#endif
RAPPSON_NOINLINE void* operator new(std::size_t n){
    if(trackAudioAllocations)++audioAllocations;
    if(auto* p=std::malloc(n?n:1))return p;
    throw std::bad_alloc();
}
RAPPSON_NOINLINE void* operator new[](std::size_t n){return ::operator new(n);}
RAPPSON_NOINLINE void operator delete(void* p)noexcept{std::free(p);}
RAPPSON_NOINLINE void operator delete[](void* p)noexcept{std::free(p);}
RAPPSON_NOINLINE void operator delete(void* p,std::size_t)noexcept{std::free(p);}
RAPPSON_NOINLINE void operator delete[](void* p,std::size_t)noexcept{std::free(p);}

using namespace rappson;
using namespace rappson::dsp;
static unsigned checks=0;
static void require(bool ok,const char* reason){
    ++checks;if(!ok){std::cerr<<"RAPPSON_DSP_FAIL "<<reason<<std::endl;std::exit(1);}
}
static Snapshot clean(){
    PreviewPort p;p.write(Param::scale,2);p.write(Param::tune,0);p.write(Param::fxOn,0);
    p.write(Param::humanize,0);p.write(Param::retune,0);p.write(Param::play,0);
    return p.capture();
}
static void put(Snapshot& s,Param p,float v){s[index(p)]=sanitize(p,v);}
static std::vector<float> signal(double rate,double hz,double seconds=.55){
    std::vector<float> x(static_cast<std::size_t>(rate*seconds));
    for(std::size_t i=0;i<x.size();++i){
        const double phase=2.*3.141592653589793*hz*static_cast<double>(i)/rate;
        x[i]=static_cast<float>(.18*std::sin(phase)+.035*std::sin(2*phase+.2)+.019*std::sin(3*phase+.7));
    }
    return x;
}
struct Render {std::vector<float> pcm;Engine::Telemetry telemetry;unsigned latency=0;};
static Render render(const std::vector<float>& x,double rate,const Snapshot& s,int block,
                     Engine::LatencyMode mode=Engine::LatencyMode::balanced32){
    auto e=std::make_unique<Engine>();require(e->prepare(rate,mode),"prepare");
    e->setParameters(s);auto out=x;
    for(std::size_t i=0;i<out.size();i+=static_cast<unsigned>(block)){
        const int n=static_cast<int>(std::min<std::size_t>(static_cast<unsigned>(block),out.size()-i));
        e->processPrepared(out.data()+i,nullptr,n);
    }
    for(float v:out)require(std::isfinite(v)&&std::abs(v)<=8.f,"finite bounded PCM");
    return {std::move(out),e->telemetry(),e->latencySamples()};
}
static double frequency(const std::vector<float>& v,double rate,double expected){
    const int begin=static_cast<int>(rate*.24),end=static_cast<int>(rate*.49);
    const int lo=static_cast<int>(rate/(expected*1.22)),hi=static_cast<int>(rate/(expected*.78));
    double best=-2.;int selected=0;
    auto corr=[&](int d){
        double xy=0,xx=0,yy=0;
        for(int i=begin;i<end;i+=2){const auto a=v[static_cast<std::size_t>(i)],b=v[static_cast<std::size_t>(i-d)];xy+=a*b;xx+=a*a;yy+=b*b;}
        return xy/std::sqrt(xx*yy+1.e-30);
    };
    for(int d=lo;d<=hi;++d){const double c=corr(d);if(c>best){best=c;selected=d;}}
    require(best>.65&&selected>0,"periodic output");
    const auto a=corr(selected-1),b=corr(selected),c=corr(selected+1);
    const auto den=a-2*b+c;
    return rate/(selected+(std::abs(den)>1.e-12?std::clamp(.5*(a-c)/den,-.5,.5):0.));
}
static double rmsDiff(const std::vector<float>& a,const std::vector<float>& b,std::size_t start){
    double sum=0;for(auto i=start;i<a.size();++i){const double d=a[i]-b[i];sum+=d*d;}
    return std::sqrt(sum/std::max<std::size_t>(1,a.size()-start));
}
static void latencyAndPitch(){
    for(double rate:{32000.,44100.,48000.,96000.,192000.}){
        auto s=clean();put(s,Param::bypass,1);
        auto e=std::make_unique<Engine>();require(e->prepare(rate),"rate prepare");
        e->setParameters(s);
        std::vector<float> l(static_cast<std::size_t>(rate*.14)),r=l;
        for(std::size_t i=0;i<l.size();++i){l[i]=static_cast<float>((static_cast<int>(i%31)-15)*.007);r[i]=static_cast<float>((static_cast<int>(i%17)-8)*.013);}
        const auto a=l,b=r;e->processPrepared(l.data(),r.data(),static_cast<int>(l.size()));
        const auto d=e->latencySamples();
        require(d==static_cast<unsigned>(std::lround(rate*.032)),"published delay");
        for(std::size_t i=0;i<l.size();++i)require(l[i]==(i<d?0.f:a[i-d])&&r[i]==(i<d?0.f:b[i-d]),"exact stereo latency bypass");
        if(rate>96000)continue;
        auto input=signal(rate,220.*std::exp2(.36/12.));
        s=clean();put(s,Param::tune,1);
        const auto tuned=render(input,rate,s,64);
        const auto detected=tuned.telemetry.inputHz;
        const auto hz=frequency(tuned.pcm,rate,220.);
        std::cout<<"RAPPSON_TUNE rate="<<rate<<" detected="<<detected<<" output_hz="<<hz<<" latency="<<tuned.latency<<std::endl;
        require(std::abs(detected-224.623)<3.0,"pitch detector accuracy");
        require(std::abs(hz-220.)<3.0,"hard tune output accuracy");
        require(tuned.pcm==render(input,rate,s,257).pcm,"block partition identity");
        put(s,Param::humanize,100);const auto natural=render(input,rate,s,127);
        require(std::abs(natural.telemetry.correctionCents)<std::abs(tuned.telemetry.correctionCents)*.7f,"humanize sustained policy");
    }
    auto s=clean();put(s,Param::fxOn,1);
    for(unsigned i=0;i<7;++i)put(s,offset(Param::fx0,i),i==0?1.f:0.f);
    put(s,Param::fxX0,7);
    const auto shifted=render(signal(48000,220.),48000,s,64);
    const double wanted=220.*std::exp2(7./12.),hz=frequency(shifted.pcm,48000,wanted);
    std::cout<<"RAPPSON_CREATIVE_SHIFT wanted="<<wanted<<" output_hz="<<hz<<std::endl;
    require(std::abs(hz-wanted)<wanted*.025,"creative shift accuracy");
    put(s,Param::fxX0,-12);put(s,Param::input,2);
    auto low=render(signal(48000,82.),48000,s,127,Engine::LatencyMode::creative48);
    const auto lowHz=frequency(low.pcm,48000,41.);
    std::cout<<"RAPPSON_LOW_OCTAVE output_hz="<<lowHz<<" latency="<<low.latency<<std::endl;
    require(std::abs(lowHz-41.)<2.0,"low octave creative mode");
}
static void fieldMusicality(){
    NoteDecision n;const unsigned mask=0xfffu;
    require(n.update(69.f,69,mask,.98f,6)==69,"initial note");
    for(int i=0;i<40;++i)require(n.update(i%2?69.51f:69.49f,i%2?70:69,mask,.94f,6)==69,"boundary vibrato stable");
    require(n.update(70.f,70,mask,.98f,6)==70,"clear transition immediate");
    n.reset();require(n.update(69.f,69,mask,.98f,6)==69,"reset");
    for(int i=0;i<5;++i)require(n.update(69.68f,70,mask,.87f,6)==69,"ambiguous transition dwell");
    require(n.update(69.68f,70,mask,.87f,6)==70,"confirmed transition");
    require(n.update(69.f,69,1u<<9,.98f,6)==69,"removed note immediately changes");
    LeadActivity activity;
    require(!activity.update(.001f,1.f,true),"unity dry");
    require(activity.update(.03f,1.f,true),"correction admission");
    for(int i=0;i<7;++i)require(activity.update(.003f,1.f,true),"unity dwell");
    require(!activity.update(.003f,1.f,true),"unity stops independent clock");
    require(!activity.update(.01f,1.f,true),"unity hysteresis");
    require(activity.update(.03f,1.f,true)&&!activity.update(.03f,1.f,false),"unvoiced stops admission");
    DisplayNote display;
    require(display.update(9,true)==9,"display acquire");
    for(int i=0;i<20;++i)require(display.update(i%2?10:9,true)==9,"single-frame display flicker rejected");
    require(display.update(10,true)==10,"display persistent new note");
    require(display.update(-1,true)==10&&display.update(-1,true)==-1,"display short dropout hold");
    require(display.update(2,true)==2&&display.update(2,false)==-1,"display inactive clears");
    for(double rate:{32000.,48000.,96000.,192000.}){
        CreativeFx echo;echo.prepare(rate);
        const auto d=static_cast<unsigned>(rate*.1);
        for(unsigned i=0;i<d;++i)echo.echo({},100.f,.60f,1.f);
        std::array<double,3> l{},r{};
        for(unsigned i=0;i<4*d;++i){
            const Stereo in=i==0?Stereo{.5f,.5f}:Stereo{};
            const auto out=echo.echo(in,100.f,.60f,1.f);
            require(std::isfinite(out.l)&&std::isfinite(out.r),"echo finite");
            if(i<d)require(out.l==in.l&&out.r==in.r,"dry direct");
            if(i>=d&&i<4*d){const auto k=i/d-1;l[k]+=out.l*out.l;r[k]+=out.r*out.r;}
        }
        require(l[0]>1.e-4&&r[0]<l[0]*.001,"first repeat left");
        require(r[1]>1.e-5&&l[1]<r[1]*.001,"second repeat right");
        require(l[2]>1.e-6&&r[2]<l[2]*.001,"third repeat left");
        require(l[2]<r[1]&&r[1]<l[0],"decaying repeats");
        std::cout<<"PINGPONG rate="<<rate<<" L1="<<l[0]<<" R2="<<r[1]<<" L3="<<l[2]<<std::endl;
    }
}
static void fxAndMotion(){
    constexpr double rate=48000;auto x=signal(rate,220.,.7);
    for(std::size_t i=0;i<x.size();++i)if(i>12000&&i<18000)x[i]=0;
    const auto dry=render(x,rate,clean(),64);
    for(unsigned i=0;i<7;++i){
        auto s=clean();put(s,Param::fxOn,1);
        for(unsigned j=0;j<7;++j)put(s,offset(Param::fx0,j),i==j?1.f:0.f);
        put(s,offset(Param::fxX0,i),i==0?7.f:i==2?30.f:i==5?80.f:i==6?11.f:i==4?100.f:85.f);
        if(i>=3)put(s,offset(Param::mix0,i-3),100);
        const auto wet=render(x,rate,s,64);
        const double difference=rmsDiff(dry.pcm,wet.pcm,6000);
        std::cout<<"RAPPSON_FX "<<fxSpecs[i].name<<" residual_rms="<<difference<<std::endl;
        require(difference>.001,"FX has audible-domain numerical effect");
        require(wet.pcm==render(x,rate,s,257).pcm,"FX chunk identity");
        if(i>=3){
            put(s,Param::fxOrder,static_cast<float>(removeFx(0,i-3)));
            const auto absent=render(x,rate,s,64);
            require(absent.pcm==dry.pcm,"removed FX is dry");
        }
    }
    // Below threshold the compressor is correctly transparent.
    {auto s=clean();put(s,Param::fxOn,1);
     for(unsigned j=0;j<7;++j)put(s,offset(Param::fx0,j),j==4?1.f:0.f);
     put(s,Param::fxX4,15);put(s,Param::mix1,100);
     require(render(x,rate,s,64).pcm==dry.pcm,"compressor below threshold transparent");}
    auto s=clean();put(s,Param::play,1);put(s,Param::trigger,2);put(s,Param::rate,0);
    put(s,Param::gate,100);put(s,Param::scaleLock,0);put(s,Param::step0,7);
    const auto shifted=render(signal(rate,220.),rate,s,64);
    require(std::abs(frequency(shifted.pcm,rate,329.63)-329.63)<9.,"manual Motion shifts audio");
    MotionClock clock;clock.prepare(rate);
    clock.update(true,2,true,false);
    unsigned active=0;
    for(int i=0;i<12000;++i){const auto pos=clock.tick(120,2,.5f,true);if(pos.active)++active;}
    require(active>=5999&&active<=6001,"gate sample count");
    require(clock.tick(120,2,1,true).step==1,"sample-clock step");
    clock.reset();clock.update(true,1,true,false);require(!clock.tick(120,2,1,true).active,"MIDI armed idle");
    clock.update(true,1,true,true);require(clock.tick(120,2,1,true).active,"MIDI trigger");
    clock.reset();clock.update(false,0,true,false);clock.update(true,0,true,false);
    require(clock.tick(120,2,1,true).active,"auto arm on voiced");
}
static void mailboxAndStress(){
    EnginePort port;auto initial=port.capture(),next=initial;
    put(next,Param::humanize,91);put(next,Param::fxOrder,383);
    std::atomic<bool> done{false};
    std::thread writer([&]{
        for(int i=0;i<20000;++i)port.restore((i&1)?next:initial);
        done.store(true);
    });
    Snapshot value=initial;std::uint64_t revision=0;
    unsigned accepted=0;do{
        if(port.mailbox().read(value,revision)){++accepted;require(value==initial||value==next,"compound snapshot coherence");}
    }while(!done.load());
    writer.join();require(accepted>0,"mailbox read");
    auto e=std::make_unique<Engine>();require(e->prepare(48000),"stress prepare");
    auto s=clean();put(s,Param::tune,1);port.restore(s);
    std::array<float,257> l{},r{};
    double worst=0,total=0;unsigned samples=0;
    for(unsigned block=0;block<1800;++block){
        const int n=1+static_cast<int>((block*71)%257);
        if(block%13==0){
            put(s,Param::fxOn,1);put(s,Param::fxOrder,static_cast<float>(block%384));
            put(s,Param::humanize,static_cast<float>(block%101));put(s,Param::bypass,(block%91)==0?1.f:0.f);
            put(s,Param::fxX5,20.f+static_cast<float>(block%981));port.restore(s);
        }
        for(int i=0;i<n;++i){const auto t=samples+static_cast<unsigned>(i);l[static_cast<std::size_t>(i)]=.21f*std::sin(.028f*static_cast<float>(t));r[static_cast<std::size_t>(i)]=l[static_cast<std::size_t>(i)]*.83f;}
        if(block%51==0)l[0]=std::numeric_limits<float>::quiet_NaN();
        const auto begin=std::chrono::steady_clock::now();
        trackAudioAllocations=true;e->process(l.data(),r.data(),n,port.mailbox());trackAudioAllocations=false;
        const auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-begin).count();
        total+=seconds;worst=std::max(worst,seconds);samples+=static_cast<unsigned>(n);
        for(int i=0;i<n;++i)require(std::isfinite(l[static_cast<std::size_t>(i)])&&std::isfinite(r[static_cast<std::size_t>(i)]),"automation finite");
    }
    std::cout<<"RAPPSON_PROFILE audio_seconds="<<samples/48000.<<" compute_seconds="<<total<<" realtime_fraction="<<total*48000./samples<<" max_callback_ms="<<worst*1000.<<" engine_bytes="<<sizeof(Engine)<<" prepared_storage_bytes="<<e->preparedStorageBytes()<<" audio_cpp_allocations="<<audioAllocations<<std::endl;
    require(audioAllocations==0,"ordinary C++ allocations on process thread");
    // Wall-clock performance is evidence, not a hard real-time scheduler proof.
    require(total*48000./samples<.5,"gross realtime throughput");
}
static void dynamicVoice(){
    constexpr double rate=48000;
    auto input=signal(rate,180.,1.2);
    std::uint32_t random=17;
    for(std::size_t i=0;i<input.size();++i){
        const double t=i/rate;
        random=random*1664525u+1013904223u;
        const float noise=static_cast<float>(static_cast<int>(random>>16)-32768)/32768.f;
        if(t<.12||(t>.49&&t<.62)||(t>.98))input[i]=0;
        else if((t>.12&&t<.20)||(t>.62&&t<.70))input[i]=.08f*noise;
        else if(t>.70)input[i]=.18f*std::sin(static_cast<float>(2.*pi*293.66*t));
    }
    auto s=clean();put(s,Param::tune,1);put(s,Param::input,2);
    const auto a=render(input,rate,s,64),b=render(input,rate,s,257);
    require(a.pcm==b.pcm,"phrase and pitch-jump block identity");
    const auto dry=render(input,rate,clean(),64);
    // After release, no stale synthesized pitch or gain on isolated noise.
    const auto start=static_cast<std::size_t>(rate*.15)+a.latency,end=static_cast<std::size_t>(rate*.18)+a.latency;
    for(auto i=start;i<end;++i)require(a.pcm[i]==dry.pcm[i],"unvoiced fricative dry");
    require(!a.telemetry.voiced&&a.telemetry.targetNote==-1,"silence releases pitch target");
}
static void liveProfiles(){
    for(const auto mode:{Engine::LatencyMode::fast12,Engine::LatencyMode::live20}){
        const double ms=mode==Engine::LatencyMode::fast12?12.:20.;
        for(double rate:{32000.,44100.,48000.,96000.,192000.}){
            auto s=clean();put(s,Param::bypass,1);
            auto x=signal(rate,220.,.15);
            auto dry=render(x,rate,s,127,mode);
            require(dry.latency==static_cast<unsigned>(std::lround(rate*ms*.001)),"live published delay");
            for(std::size_t i=0;i<x.size();++i)
                require(dry.pcm[i]==(i<dry.latency?0.f:x[i-dry.latency]),"live exact delay");
            if(rate>96000.)continue;
            for(double target:{220.,329.6275569,440.}){
                auto in=signal(rate,target*std::exp2(.36/12.));
                s=clean();put(s,Param::tune,1);put(s,Param::input,3);
                auto a=render(in,rate,s,64,mode);
                const auto hz=frequency(a.pcm,rate,target);
                const auto err=1200.*std::log2(hz/target);
                std::cout<<"RAPPSON_LIVE ms="<<ms<<" rate="<<rate<<" target="<<target<<" output="<<hz<<" cents="<<err<<" confidence="<<a.telemetry.confidence<<std::endl;
                require(std::abs(err)<20.,"live hard tune error");
                require(a.telemetry.voiced,"live voiced observation");
                require(a.pcm==render(in,rate,s,257,mode).pcm,"live partition identity");
            }
            auto in=signal(rate,82.);
            s=clean();put(s,Param::input,2);put(s,Param::fxOn,1);
            for(unsigned i=0;i<7;++i)put(s,offset(Param::fx0,i),i==0?1.f:0.f);
            put(s,Param::fxX0,-12);
            auto low=render(in,rate,s,64,mode);
            if(mode==Engine::LatencyMode::fast12){
                require(!low.telemetry.voiced,"fast profile rejects synthetic sub-range");
                auto baseline=render(in,rate,clean(),64,mode);
                require(low.pcm==baseline.pcm,"fast unsupported pitch dry fallback");
            }else require(low.telemetry.limited,"live constrained octave flagged");
        }
    }
}
static void meterPartitionIdentity(){
    auto s=clean();put(s,Param::tune,1);put(s,Param::humanize,70);put(s,Param::retune,3);
    unsigned cases=0;std::size_t samples=0;
    for(double rate:{32000.,44100.,48000.,96000.}){
        auto plain=signal(rate,223.,.35),split=plain;
        auto a=std::make_unique<M7BFocusedEngine>(),b=std::make_unique<M7BFocusedEngine>();
        require(a->prepare(rate,LatencyMode::balanced32,QualityMode::advanced)&&
                b->prepare(rate,LatencyMode::balanced32,QualityMode::advanced)&&
                a->trySetParameters(s)&&b->trySetParameters(s),"meter partition prepare");
        MeterCadence cadence;cadence.prepare(rate);MeterMailbox mailbox;
        std::size_t at=0;unsigned ticks=0;
        for(unsigned block=0;at<plain.size();++block){
            constexpr int blocks[]{64,127,4096,257,8192,1024};
            const int n=static_cast<int>(std::min(plain.size()-at,static_cast<std::size_t>(blocks[block%6])));
            a->processPrepared(plain.data()+at,nullptr,n);
            int cursor=0;
            trackAudioAllocations=true;
            while(cursor<n){
                const int count=cadence.span(n-cursor);
                b->processPrepared(split.data()+at+cursor,nullptr,count);cursor+=count;
                if(cadence.advance(count)){
                    const auto& f=b->telemetry();
                    mailbox.publish({f.inputHz,f.correctionCents,f.inputPeak,f.outputPeak,f.targetNote,f.motionStep,f.voiced,f.limited,true,true});
                    ++ticks;
                }
            }
            trackAudioAllocations=false;
            at+=static_cast<std::size_t>(n);
        }
        require(plain==split,"M7B exact PCM with sample-clock telemetry");
        require(audioAllocations==0,"meter split and publication allocate nothing");
        require(ticks==static_cast<unsigned>(plain.size()*MeterCadence::hz/static_cast<std::size_t>(rate)),"meter ticks count");
        MeterFrame frame;std::uint32_t rev=0;bool lost=false;unsigned read=0;
        while(mailbox.readNext(frame,rev,lost)){require(!lost&&frame.active,"meter coherent history");++read;}
        require(read==ticks,"meter history retained");++cases;samples+=plain.size();
    }
    std::cout<<"RAPPSON_METER_PCM cases="<<cases<<" samples="<<samples<<" exact=1 allocations=0\n";
}
int main(){
    meterPartitionIdentity();
    liveProfiles();
    fieldMusicality();
    latencyAndPitch();fxAndMotion();mailboxAndStress();dynamicVoice();
    std::cout<<"RAPPSON_DSP_PASS checks="<<checks<<std::endl;
}
