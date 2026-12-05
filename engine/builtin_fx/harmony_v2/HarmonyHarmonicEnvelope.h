// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
namespace arsonmix::harmony_v2 {
// M2.2: one source spectrum per processor, independent destination spectra.
// For the original 512 point two-period window, X[2k] = DFT256(x[n]+x[n+256])[k].
// Same measured harmonics, half-length FFT, no reduced window or PCM delay.
// Fixed storage, audio-thread ownership, no allocation/lock/worker.
template<std::size_t Roles>
class HarmonicEnvelopeBank final {
    static_assert(Roles>=1&&Roles<=3);
    static constexpr int N=256,packed=N/2,ringSize=2048,bands=5,gridSize=241;
    static constexpr double pi=3.14159265358979323846;
    static constexpr float limit=.3684136149f;
    static constexpr std::array<float,bands> hz{550,1000,1700,2800,4300};
    struct Complex{float r=0,i=0;};
    struct Lowpass{
        float g=0,k=0,a=0,s1=0,s2=0;
        void prepare(float G,float K) noexcept{g=G;k=K;a=1.f/(1.f+g*(g+k));s1=s2=0;}
        float process(float x) noexcept{
            const float v1=a*(s1+g*(x-s2)),v2=s2+g*v1;
            s1=2*v1-s1;s2=2*v2-s2;return v2;
        }
    };
    struct Grid{std::array<float,bands> basis{};float compensation=0;};
    struct Spectrum{
        std::array<float,N/2> power{},logAmp{};
        float peak=0,f0=0;
        std::uint64_t tick=0,generation=0;
    };
    enum class Work{idle,sample,fft,peak,fit,solve};
    struct Channel{
        std::array<float,ringSize> history{};
        std::array<Complex,packed> fft{};
        std::array<Lowpass,2> lp{};
        Spectrum spectrum{};
        Work work=Work::idle;
        int sample=0,stage=2,butterfly=0,harmonic=1,warm=0;
        float f0=0,period=0;
        std::uint64_t snapshot=0;
        void reset() noexcept{
            work=Work::idle;warm=0;
            for(auto& f:lp)f.s1=f.s2=0;
        }
    };
    struct Eq{float b0=0,a1=0,a2=0,z1=0,z2=0,gain=0,target=0;};
    struct Role{
        Channel dst;
        Spectrum sourceSnapshot{}; // opt-in frozen source epoch
        std::array<Eq,bands> eq{};
        std::array<float,bands> means{},rhs{};
        std::array<std::array<float,bands>,bands> gram{};
        float weight=0,targetSum=0,quality=0,warp=1,maxDb=0;
        int rows=0,fit=1;
        std::uint64_t generation=0,accepted=0;
        float sourceF0=0;
        bool trusted=false,colourActive=false;
    };
public:
    struct WorkStats{
        std::uint64_t sourceFfts=0,wetFfts=0,butterflies=0,sourceFrames=0;
        unsigned maxButterfliesPerTick=0;
    };
    void prepare(double rate) noexcept{
        *this=HarmonicEnvelopeBank{};
        if(!std::isfinite(rate)||rate<32000.||rate>192000.)return;
        decimation_=std::max(1,int(rate/24000.));ar_=float(rate/decimation_);
        warm_=int(std::ceil(ar_*.040));hop_=int(std::ceil(ar_*.012));
        smooth_=float(-std::expm1(-1./(rate*.025)));
        const double g=std::tan(pi*4800./rate);
        const auto init=[&](Channel& c){
            c.lp[0].prepare(float(g),1.847759065f);c.lp[1].prepare(float(g),.765366865f);
        };
        init(source_);
        for(auto& r:roles_){init(r.dst);for(int b=0;b<bands;++b){
            const double w=2*pi*hz[b]/rate,a=std::sin(w)/2.5;
            r.eq[b].b0=float(a/(1+a));r.eq[b].a1=float(-2*std::cos(w)/(1+a));
            r.eq[b].a2=float((1-a)/(1+a));
        }}
        for(int i=0;i<N;++i){
            window_[i]=float(.5-.5*std::cos(pi*i/N));
            window_[i+N]=float(.5-.5*std::cos(pi*(i+N)/N));
            if(i<packed){
                unsigned x=unsigned(i),r=0;for(int j=0;j<7;++j){r=(r<<1)|(x&1u);x>>=1;}
                reverse_[i]=int(r);
                twiddle_[i]={float(std::cos(2*pi*i/N)),float(-std::sin(2*pi*i/N))};
            }
        }
        for(int i=0;i<gridSize;++i){
            const double f=20.*i,warped=std::tan(pi*f/rate),x=warped/g,u=pi*f/ar_;
            const double sinc=u>1.e-8?std::sin(u)/u:1.;
            grid_[i].compensation=float(.5*std::log1p(std::pow(x,8))-2.*std::log(sinc));
            for(int b=0;b<bands;++b){
                const double q=warped/std::tan(pi*hz[b]/rate),k=q/1.25;
                grid_[i].basis[b]=float(k*k/((1-q*q)*(1-q*q)+k*k));
            }
        }
    }
    void clearRole(std::size_t i) noexcept{
        auto& r=roles_[i];r.dst.reset();r.trusted=false;r.colourActive=false;r.generation=0;r.sourceF0=0;
        for(auto& e:r.eq)e.z1=e.z2=e.gain=e.target=0;
    }
    void clearDormant() noexcept{
        source_.reset();published_.generation=0;sourceTrusted_=false;
        for(std::size_t i=0;i<Roles;++i)clearRole(i);
    }
    // Always exactly once per audio sample before processRole(). Absolute
    // clock is independent of callback partition and role activation.
    void pushSource(float input,bool trusted,float f0,bool liveCalibration=false,bool shortHistory=false) noexcept{
        liveCalibration_=liveCalibration;shortHistory_=shortHistory;ticked_=false;
        if(ar_<=0)return;
        trusted=trusted&&std::isfinite(f0)&&f0>=65&&f0<=1200;
        // F0 is a control snapshot, not audio-rate modulation. Only
        // re-evaluate epoch agreement when the snapshot or trust changes.
        if(trusted!=sourceTrusted_||(trusted&&f0!=currentF0_)){
            if(!trusted||(sourceTrusted_&&std::abs(f0-currentF0_)>.08f*currentF0_)){
                if(sourceTrusted_||published_.generation){source_.reset();published_.generation=0;}
            }
            if(trusted&&source_.work!=Work::idle&&std::abs(f0-source_.f0)>.08f*source_.f0)
                source_.work=Work::idle;
            if(trusted&&published_.generation&&std::abs(f0-published_.f0)>.08f*published_.f0)
                published_.generation=0;
            sourceTrusted_=trusted;currentF0_=trusted?f0:0.f;
        }
        const float filtered=trusted?source_.lp[1].process(source_.lp[0].process(input)):0.f;
        if(++decCounter_<decimation_)return;
        decCounter_=0;ticked_=true;++tick_;tickButterflies_=0;
        if(!trusted)return;
        source_.history[index(tick_)]=filtered;
        source_.warm=std::min(ringSize,source_.warm+1);
        if(++hopCounter_>=hop_){
            hopCounter_=0;
            if(source_.warm>=requiredHistory(f0)&&source_.work==Work::idle)begin(source_,f0,tick_);
        }
        if(source_.work!=Work::idle&&advanceSpectrum(source_,true)){
            published_=source_.spectrum;
            published_.generation=++generation_;++stats_.sourceFrames;
            source_.work=Work::idle;
        }
    }
    float processRole(std::size_t i,float wet,bool trusted,float targetF0,
                      float quality=1.f,float warp=1.f,bool sparseNeutral=false) noexcept{
        if(ar_<=0)return wet;
        auto& r=roles_[i];auto& c=r.dst;
        trusted=trusted&&sourceTrusted_&&std::isfinite(targetF0)&&targetF0>=65&&targetF0<=1800&&
            std::isfinite(quality)&&quality>=.5f&&std::isfinite(warp);
        warp=std::clamp(warp,.70710678f,1.41421356f);
        if(!trusted){
            if(r.trusted){c.warm=0;c.work=Work::idle;r.generation=0;neutral(r);}
        }else if(ticked_&&r.generation&&(!published_.generation||
            std::abs(currentF0_-r.sourceF0)>.08f*r.sourceF0||
            std::abs(targetF0-c.f0)>.08f*c.f0||std::abs(warp-r.warp)>.04f)){
            c.work=Work::idle;r.generation=0;neutral(r);
        }
        r.trusted=trusted;
        const float filtered=c.lp[1].process(c.lp[0].process(wet));
        if(ticked_){
            c.history[index(tick_)]=filtered;
            if(trusted)c.warm=std::min(ringSize,c.warm+1);
            // Source publication is immutable until next generation. Abort
            // an unfinished fit rather than mixing two different epochs.
            if(!shortHistory_&&c.work!=Work::idle&&r.generation!=published_.generation)c.work=Work::idle;
            // One destination slot per tick, even when all three are ready.
            if(trusted&&tick_%Roles==i){
                if(c.work==Work::idle&&published_.generation&&r.generation!=published_.generation&&
                    tick_-published_.tick<std::uint64_t(hop_)&&
                    c.warm>=requiredHistory(targetF0)+int(tick_-published_.tick)){
                    begin(c,targetF0,published_.tick);r.sourceF0=published_.f0;
                    r.generation=published_.generation;r.quality=quality;r.warp=warp;
                    if(shortHistory_)r.sourceSnapshot=published_;
                }
                if(c.work==Work::sample||c.work==Work::fft||c.work==Work::peak){
                    if(advanceSpectrum(c,false)){
                        r.fit=1;r.rows=0;r.weight=r.targetSum=0;r.means={};r.rhs={};r.gram={};
                        c.work=Work::fit;
                    }
                }else if(c.work==Work::fit){
                    for(int n=0;n<2&&r.fit<N/2&&r.fit*c.f0<=4300;++n,++r.fit)accumulate(r,r.fit);
                    if(r.fit>=N/2||r.fit*c.f0>4300)c.work=Work::solve;
                }else if(c.work==Work::solve){solve(r,quality);c.work=Work::idle;}
            }
        }
        // An exactly neutral bank is an identity. In live additive mode
        // do not run five inaudible recursive filters while waiting for
        // credible spectral evidence; target gain ramps from zero on wake.
        if(sparseNeutral&&!r.colourActive)return wet;
        if(sparseNeutral&&ticked_&&(tick_&31u)==0){
            bool neutralNow=true;
            for(const auto& e:r.eq)neutralNow&=e.target==0.f&&std::abs(e.gain)<1.e-5f;
            if(neutralNow){for(auto& e:r.eq)e.z1=e.z2=e.gain=0.f;r.colourActive=false;return wet;}
        }
        float y=wet;
        for(auto& e:r.eq){
            e.gain+=smooth_*(e.target-e.gain);
            const float bp=e.b0*y+e.z1;
            e.z1=-e.a1*bp+e.z2;e.z2=-e.b0*y-e.a2*bp;y+=e.gain*bp;
        }
        return y;
    }
    std::uint64_t accepted(std::size_t i)const noexcept{return roles_[i].accepted;}
    float maxDb(std::size_t i)const noexcept{return roles_[i].maxDb;}
    WorkStats workStats()const noexcept{return stats_;}
private:
    int requiredHistory(float f0) const noexcept {
        // Two complete periods plus anti-alias filter settling. The old
        // fixed 40 ms warm-up discarded usable short voiced fragments.
        return (liveCalibration_||shortHistory_)?std::min(warm_,int(std::ceil(ar_*(2.f/f0+.006f)))+2):warm_;
    }
    static int index(std::uint64_t t) noexcept{return int(t&(ringSize-1));}
    static void neutral(Role& r) noexcept{for(auto& e:r.eq)e.target=0;}
    void begin(Channel& c,float f0,std::uint64_t tick) noexcept{
        c.f0=f0;c.period=ar_/f0;c.snapshot=tick;c.sample=0;c.work=Work::sample;
    }
    static float history(const Channel& c,std::uint64_t at,float age) noexcept{
        const int n=int(age);const float f=age-n;
        const int i=index(at-std::uint64_t(n));
        return c.history[i]+f*(c.history[(i+ringSize-1)&(ringSize-1)]-c.history[i]);
    }
    static void butterfly(Channel& c,int a,int b,Complex w) noexcept{
        const auto u=c.fft[a],v=c.fft[b];
        const Complex p{w.r*v.r-w.i*v.i,w.r*v.i+w.i*v.r};
        c.fft[a]={u.r+p.r,u.i+p.i};c.fft[b]={u.r-p.r,u.i-p.i};
    }
    Grid response(float f)const noexcept{
        const float p=std::clamp(f*.05f,0.f,float(gridSize-1));
        const int i=std::min(int(p),gridSize-2);const float u=p-i;
        Grid r;
        for(int b=0;b<bands;++b)r.basis[b]=grid_[i].basis[b]+u*(grid_[i+1].basis[b]-grid_[i].basis[b]);
        r.compensation=grid_[i].compensation+u*(grid_[i+1].compensation-grid_[i].compensation);return r;
    }
    // Pack the even and odd REAL samples of the folded 256-point window
    // into one 128-point complex FFT. Recover exactly the requested real
    // DFT bins; no interpolation or truncation of the spectral window.
    Complex realBin(const Channel& c,int k) const noexcept{
        const auto a=c.fft[k],other=c.fft[packed-k],w=twiddle_[k];
        const float er=.5f*(a.r+other.r),ei=.5f*(a.i-other.i);
        const float orr=.5f*(a.i+other.i),oi=.5f*(other.r-a.r);
        return {er+w.r*orr-w.i*oi,ei+w.r*oi+w.i*orr};
    }
    float compensation(float f)const noexcept{
        const float p=std::clamp(f*.05f,0.f,float(gridSize-1));
        const int i=std::min(int(p),gridSize-2);const float u=p-i;
        return grid_[i].compensation+u*(grid_[i+1].compensation-grid_[i].compensation);
    }
    bool advanceSpectrum(Channel& c,bool source) noexcept{
        switch(c.work){
        case Work::sample:
            for(int n=0;n<8&&c.sample<packed;++n,++c.sample){
                const auto folded=[&](int j){
                    const float frac=1.f-float(j)/(2*N),period=c.period;
                    const float a=window_[j]*history(c,c.snapshot,frac*2.f*period);
                    const float b=window_[j+N]*history(c,c.snapshot,(frac-.5f)*2.f*period);
                    return a+b;
                };
                const int j=2*c.sample;
                c.fft[reverse_[c.sample]]={folded(j),folded(j+1)};
            }
            if(c.sample==packed){c.stage=2;c.butterfly=0;c.work=Work::fft;}break;
        case Work::fft:
            for(int n=0;n<32&&c.stage<=packed;++n){
                const int half=c.stage/2,j=c.butterfly%half,base=(c.butterfly/half)*c.stage;
                butterfly(c,base+j,base+j+half,twiddle_[j*N/c.stage]);
                ++stats_.butterflies;++tickButterflies_;
                if(++c.butterfly==packed/2){c.butterfly=0;c.stage*=2;}
            }
            stats_.maxButterfliesPerTick=std::max(stats_.maxButterfliesPerTick,tickButterflies_);
            if(c.stage>packed){
                if(source)++stats_.sourceFfts;else ++stats_.wetFfts;
                c.spectrum={};c.spectrum.f0=c.f0;c.spectrum.tick=c.snapshot;c.harmonic=1;c.work=Work::peak;
            }break;
        case Work::peak:
            for(int n=0;n<8&&c.harmonic<N/2&&c.harmonic*c.f0<=4800;++n,++c.harmonic){
                const int k=c.harmonic;const auto z=realBin(c,k);const float p=z.r*z.r+z.i*z.i;
                c.spectrum.power[k]=p;c.spectrum.peak=std::max(c.spectrum.peak,p);
                c.spectrum.logAmp[k]=.5f*std::log(std::max(p,1.e-20f))+compensation(k*c.f0);
            }
            if(c.harmonic>=N/2||c.harmonic*c.f0>4800)return true;
            break;
        default:break;
        }
        return false;
    }
    void accumulate(Role& r,int k) noexcept{
        const auto& src=shortHistory_?r.sourceSnapshot:published_;const auto& dst=r.dst.spectrum;
        const float f=dst.f0*k,sourceFrequency=f/r.warp;
        if(f<350||f>4300||sourceFrequency<src.f0||sourceFrequency>4800)return;
        const float h=sourceFrequency/src.f0;const int lo=int(h),hi=lo+1;
        if(lo<1||hi>=N/2||hi*src.f0>4800)return;
        const float sp=std::min(src.power[lo],src.power[hi]),dp=dst.power[k];
        const float support=std::min(sp/std::max(src.peak,1.e-20f),dp/std::max(dst.peak,1.e-20f));
        if(support<.00025f)return;
        const float w=std::min(1.f,support/.001f);
        const float target=std::clamp(src.logAmp[lo]+(h-lo)*(src.logAmp[hi]-src.logAmp[lo])-dst.logAmp[k],-2.f,2.f);
        const auto basis=response(f).basis;
        r.weight+=w;r.targetSum+=w*target;++r.rows;
        for(int b=0;b<bands;++b){
            r.means[b]+=w*basis[b];r.rhs[b]+=w*basis[b]*target;
            for(int j=0;j<bands;++j)r.gram[b][j]+=w*basis[b]*basis[j];
        }
    }
    void solve(Role& r,float quality) noexcept{
        if(r.rows<6||r.weight<4.f){neutral(r);return;}
        const float inv=1.f/r.weight,mean=r.targetSum*inv;
        std::array<float,bands> z{};
        for(int b=0;b<bands;++b){
            r.rhs[b]=r.rhs[b]*inv-r.means[b]*inv*mean;
            for(int j=0;j<bands;++j)r.gram[b][j]=r.gram[b][j]*inv-r.means[b]*r.means[j]*inv*inv;
            r.gram[b][b]+=.04f;
        }
        // The neutral preservation bound remains +/-3.2 dB. Explicit
        // formant edits may use up to +/-6 dB of spectral correction;
        // fit still requires measured harmonic support and regularization.
        const float correctionLimit=liveCalibration_?limit+(.6907755f-limit)*std::min(1.f,3.f*std::abs(std::log2(r.warp))):limit;
        for(int sweep=0;sweep<10;++sweep)for(int b=0;b<bands;++b){
            float v=r.rhs[b];for(int j=0;j<bands;++j)if(j!=b)v-=r.gram[b][j]*z[j];
            z[b]=std::clamp(v/r.gram[b][b],-correctionLimit,correctionLimit);
        }
        const float q=std::min(r.quality,std::clamp(quality,0.f,1.f))*std::min(1.f,r.rows/12.f);
        for(int b=0;b<bands;++b){
            const float gain=z[b]*q;r.eq[b].target=std::expm1(gain);
            if(r.eq[b].target!=0.f)r.colourActive=true;
            r.maxDb=std::max(r.maxDb,std::abs(gain)*8.685889638f);
        }
        ++r.accepted;
    }
    Channel source_{};
    Spectrum published_{};
    std::array<Role,Roles> roles_{};
    std::array<Grid,gridSize> grid_{};
    std::array<int,packed> reverse_{};
    std::array<float,2*N> window_{};
    std::array<Complex,N/2> twiddle_{};
    WorkStats stats_{};
    float ar_=0,smooth_=0,currentF0_=0;
    std::uint64_t tick_=0,generation_=0;
    int decimation_=1,decCounter_=0,warm_=0,hop_=0,hopCounter_=0;
    unsigned tickButterflies_=0;
    bool sourceTrusted_=false,ticked_=false,liveCalibration_=false,shortHistory_=false;
};
// Single-role compatibility facade for independent acoustic oracle.
class HarmonicEnvelope final {
public:
    void prepare(double rate) noexcept{bank_.prepare(rate);}
    void clearDormant() noexcept{bank_.clearDormant();}
    float process(float source,float wet,bool trusted,float sourceF0,float targetF0,
                  float quality=1.f,float warp=1.f) noexcept{
        bank_.pushSource(source,trusted,sourceF0);
        return bank_.processRole(0,wet,trusted,targetF0,quality,warp);
    }
    std::uint64_t accepted()const noexcept{return bank_.accepted(0);}
    float maxDb()const noexcept{return bank_.maxDb(0);}
private:
    HarmonicEnvelopeBank<1> bank_;
};
}
