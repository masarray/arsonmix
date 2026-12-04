// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
namespace arsonmix::harmony_v2 {
// M2.1: compare measured harmonics on their own pitch grids, not LPC
// estimates evaluated between sparse harmonics. Two-period Hann analysis,
// pitch-normalized 512-point FFT, regularized fit of five fixed-pole EQs.
// All buffers are owned by the voice; bounded analysis work per tick.
// No new audio delay. No FFT library, allocation, lock or worker required.
class HarmonicEnvelope final {
    static constexpr int N=512, ringSize=2048, bands=5, gridSize=241;
    static constexpr double pi=3.14159265358979323846;
    static constexpr float limit=.3684136149f; // 3.2 dB per section
    static constexpr std::array<float,bands> hz{550,1000,1700,2800,4300};
    struct Complex {float r=0,i=0;};
    struct Lowpass {
        float g=0,k=0,a=0,s1=0,s2=0;
        void prepare(float G,float K) noexcept {g=G;k=K;a=1.f/(1.f+g*(g+k));s1=s2=0;}
        float process(float x) noexcept {
            const float v1=a*(s1+g*(x-s2)),v2=s2+g*v1;
            s1=2*v1-s1;s2=2*v2-s2;return v2;
        }
    };
    struct Channel {
        std::array<float,ringSize> history{};
        std::array<Complex,N> fft{};
        std::array<Lowpass,2> lp{};
        float peak=0;
    };
    struct Eq {float b0=0,a1=0,a2=0,z1=0,z2=0,gain=0,target=0;};
    struct Grid {std::array<float,bands> basis{};float compensation=0;};
    enum class Work {idle,sample,fft,peak,fit,solve};
public:
    void prepare(double rate) noexcept {
        *this=HarmonicEnvelope{};
        if(!std::isfinite(rate)||rate<32000.||rate>192000.)return;
        decimation_=std::max(1,int(rate/24000.));ar_=float(rate/decimation_);
        warm_=int(std::ceil(ar_*.040));hop_=int(std::ceil(ar_*.012));
        smooth_=float(-std::expm1(-1./(rate*.025)));
        const double cutoff=4800.,g=std::tan(pi*cutoff/rate);
        for(auto* c:{&src_,&dst_}){
            c->lp[0].prepare(float(g),1.847759065f);
            c->lp[1].prepare(float(g),.765366865f);
        }
        for(int i=0;i<N;++i){
            unsigned x=unsigned(i),r=0;for(int j=0;j<9;++j){r=(r<<1)|(x&1u);x>>=1;}
            reverse_[i]=int(r);window_[i]=float(.5-.5*std::cos(2*pi*i/N));
            if(i<N/2)twiddle_[i]={float(std::cos(2*pi*i/N)),float(-std::sin(2*pi*i/N))};
        }
        for(int b=0;b<bands;++b){
            const double w=2*pi*hz[b]/rate,a=std::sin(w)/2.5;
            eq_[b].b0=float(a/(1+a));eq_[b].a1=float(-2*std::cos(w)/(1+a));
            eq_[b].a2=float((1-a)/(1+a));
        }
        for(int i=0;i<gridSize;++i){
            const double f=20.*i,warped=std::tan(pi*f/rate),x=warped/g;
            // Remove the known fourth-order analysis lowpass amplitude.
            // This matters because source and target use different Hz.
            grid_[i].compensation=float(.5*std::log1p(std::pow(x,8)));
            for(int b=0;b<bands;++b){
                const double q=warped/std::tan(pi*hz[b]/rate),k=q/1.25;
                grid_[i].basis[b]=float(k*k/((1-q*q)*(1-q*q)+k*k));
            }
        }
    }
    void clearDormant() noexcept {
        work_=Work::idle;warmCount_=hopCount_=decCounter_=write_=0;trusted_=false;
        for(auto* c:{&src_,&dst_})for(auto& f:c->lp)f.s1=f.s2=0;
        for(auto& e:eq_){e.z1=e.z2=e.gain=e.target=0;}
        // No ring clear: 40 ms contiguous evidence is required before
        // reading a maximum 30.77 ms history; old samples cannot be read.
    }
    float process(float source,float wet,bool trusted,float sourceF0,float targetF0,
                  float quality=1.f,float warp=1.f) noexcept {
        if(ar_<=0)return wet;
        trusted=trusted&&std::isfinite(sourceF0)&&std::isfinite(targetF0)&&
            sourceF0>=65&&sourceF0<=1200&&targetF0>=65&&targetF0<=1800&&
            std::isfinite(quality)&&quality>=.5f&&std::isfinite(warp);
        if(trusted_&&!trusted){warmCount_=0;work_=Work::idle;neutral();}
        trusted_=trusted;
        source=src_.lp[1].process(src_.lp[0].process(source));
        const float filtered=dst_.lp[1].process(dst_.lp[0].process(wet));
        if(++decCounter_>=decimation_){
            decCounter_=0;write_=(write_+1)&(ringSize-1);
            src_.history[write_]=source;dst_.history[write_]=filtered;
            if(trusted_){
                warmCount_=std::min(warm_,warmCount_+1);
                // A frame may be completed only while its pitch and target
                // remain relevant. Do not publish stale fit after a note jump.
                if(work_!=Work::idle&&(std::abs(sourceF0-sourceF0_)>.08f*sourceF0_||
                    std::abs(targetF0-targetF0_)>.08f*targetF0_||
                    std::abs(warp-warp_)>.04f)){work_=Work::idle;neutral();}
                if(++hopCount_>=hop_){
                    hopCount_=0;
                    if(work_==Work::idle&&warmCount_>=warm_)begin(sourceF0,targetF0,quality,warp);
                }
                if(work_!=Work::idle)advance(quality);
            }
        }
        float y=wet;
        for(auto& e:eq_){
            e.gain+=smooth_*(e.target-e.gain);
            const float bp=e.b0*y+e.z1;
            e.z1=-e.a1*bp+e.z2;e.z2=-e.b0*y-e.a2*bp;
            y+=e.gain*bp;
        }
        return y;
    }
    std::uint64_t accepted()const noexcept{return accepted_;}
    float maxDb()const noexcept{return maxDb_;}
private:
    void neutral() noexcept {for(auto& e:eq_)e.target=0;}
    void begin(float sourceF0,float targetF0,float quality,float warp) noexcept {
        sourceF0_=sourceF0;targetF0_=targetF0;quality_=std::clamp(quality,0.f,1.f);
        warp_=std::clamp(warp,.70710678f,1.41421356f);
        snapshot_=write_;sample_=0;work_=Work::sample;
    }
    static float history(const Channel& c,int at,float age) noexcept {
        const int n=int(age);const float f=age-n;
        const auto i=(at+ringSize-n)&(ringSize-1);
        return c.history[i]+f*(c.history[(i+ringSize-1)&(ringSize-1)]-c.history[i]);
    }
    static void butterfly(Channel& c,int a,int b,Complex w) noexcept {
        const auto u=c.fft[a],v=c.fft[b];
        const Complex p{w.r*v.r-w.i*v.i,w.r*v.i+w.i*v.r};
        c.fft[a]={u.r+p.r,u.i+p.i};c.fft[b]={u.r-p.r,u.i-p.i};
    }
    static float power(const Channel& c,int k) noexcept {
        const auto x=c.fft[2*k];return x.r*x.r+x.i*x.i;
    }
    Grid response(float f)const noexcept {
        const float p=std::clamp(f*.05f,0.f,float(gridSize-1));
        const int i=std::min(int(p),gridSize-2);const float u=p-i;
        Grid r;
        for(int b=0;b<bands;++b)r.basis[b]=grid_[i].basis[b]+u*(grid_[i+1].basis[b]-grid_[i].basis[b]);
        r.compensation=grid_[i].compensation+u*(grid_[i+1].compensation-grid_[i].compensation);
        return r;
    }
    float logAmplitude(const Channel& c,int k,float f)const noexcept {
        // Linear interpolation in the history has approximate sinc^2
        // amplitude response. Undo its smooth average bias as well.
        const float u=float(pi)*f/ar_;
        const float sinc=u>1.e-5f?std::sin(u)/u:1.f;
        return .5f*std::log(std::max(power(c,k),1.e-20f))+
            response(f).compensation-2.f*std::log(sinc);
    }
    void accumulate(int k) noexcept {
        const float f=targetF0_*k,sourceFrequency=f/warp_;
        if(f<350.f||f>4300.f||sourceFrequency<sourceF0_||sourceFrequency>4800.f)return;
        const float h=sourceFrequency/sourceF0_;const int lo=int(h),hi=lo+1;
        if(lo<1||hi>=N/4||hi*sourceF0_>4800.f)return;
        const float sp=std::min(power(src_,lo),power(src_,hi)),dp=power(dst_,k);
        // Reject harmonics near the noise floor, not merely quiet clips.
        // Relative floor -36 dB; interpolate only between measured partials.
        const float support=std::min(sp/std::max(src_.peak,1.e-20f),dp/std::max(dst_.peak,1.e-20f));
        if(support<.00025f)return;
        const float w=std::min(1.f,support/.001f);
        const float l=logAmplitude(src_,lo,lo*sourceF0_),r=logAmplitude(src_,hi,hi*sourceF0_);
        const float target=std::clamp(l+(h-lo)*(r-l)-logAmplitude(dst_,k,f),-2.f,2.f);
        const auto basis=response(f).basis;
        weight_+=w;targetSum_+=w*target;++rows_;
        for(int b=0;b<bands;++b){
            means_[b]+=w*basis[b];rhs_[b]+=w*basis[b]*target;
            for(int j=0;j<bands;++j)gram_[b][j]+=w*basis[b]*basis[j];
        }
    }
    void solve(float quality) noexcept {
        if(rows_<6||weight_<4.f){neutral();return;}
        const float inv=1.f/weight_,mean=targetSum_*inv;
        std::array<float,bands> z{};
        for(int b=0;b<bands;++b){
            rhs_[b]=rhs_[b]*inv-means_[b]*inv*mean;
            for(int j=0;j<bands;++j)gram_[b][j]=gram_[b][j]*inv-means_[b]*means_[j]*inv*inv;
            gram_[b][b]+=.04f; // regularized log-gain solution, not a boost heuristic
        }
        for(int sweep=0;sweep<10;++sweep)for(int b=0;b<bands;++b){
            float r=rhs_[b];for(int j=0;j<bands;++j)if(j!=b)r-=gram_[b][j]*z[j];
            z[b]=std::clamp(r/gram_[b][b],-limit,limit);
        }
        const float q=std::min(quality_,std::clamp(quality,0.f,1.f))*std::min(1.f,rows_/12.f);
        for(int b=0;b<bands;++b){
            const float gain=z[b]*q;
            eq_[b].target=std::expm1(gain);maxDb_=std::max(maxDb_,std::abs(gain)*8.685889638f);
        }
        ++accepted_;
    }
    void advance(float quality) noexcept {
        switch(work_){
        case Work::sample:
            // 16 samples from each immutable history snapshot per tick.
            for(int n=0;n<16&&sample_<N;++n,++sample_){
                const float frac=1.f-float(sample_)/N;
                const auto ix=reverse_[sample_];
                src_.fft[ix]={window_[sample_]*history(src_,snapshot_,frac*2.f*ar_/sourceF0_),0};
                dst_.fft[ix]={window_[sample_]*history(dst_,snapshot_,frac*2.f*ar_/targetF0_),0};
            }
            if(sample_==N){stage_=2;butterfly_=0;work_=Work::fft;}break;
        case Work::fft:
            for(int n=0;n<32&&stage_<=N;++n){
                const int half=stage_/2,j=butterfly_%half,base=(butterfly_/half)*stage_;
                const auto w=twiddle_[j*N/stage_];
                butterfly(src_,base+j,base+j+half,w);butterfly(dst_,base+j,base+j+half,w);
                if(++butterfly_==N/2){butterfly_=0;stage_*=2;}
            }
            if(stage_>N){src_.peak=dst_.peak=0;harmonic_=1;work_=Work::peak;}break;
        case Work::peak:
            for(int n=0;n<8&&harmonic_<N/4;++n,++harmonic_){
                if(harmonic_*sourceF0_<=4800)src_.peak=std::max(src_.peak,power(src_,harmonic_));
                if(harmonic_*targetF0_<=4800)dst_.peak=std::max(dst_.peak,power(dst_,harmonic_));
            }
            if(harmonic_==N/4){
                harmonic_=1;rows_=0;weight_=targetSum_=0;means_={};rhs_={};gram_={};
                work_=Work::fit;
            }break;
        case Work::fit:
            for(int n=0;n<2&&harmonic_<N/4&&harmonic_*targetF0_<=4300;++n,++harmonic_)accumulate(harmonic_);
            if(harmonic_>=N/4||harmonic_*targetF0_>4300)work_=Work::solve;
            break;
        case Work::solve:solve(quality);work_=Work::idle;break;
        default:break;
        }
    }
    Channel src_{},dst_{};
    std::array<Eq,bands> eq_{};
    std::array<Grid,gridSize> grid_{};
    std::array<int,N> reverse_{};
    std::array<float,N> window_{};
    std::array<Complex,N/2> twiddle_{};
    std::array<float,bands> means_{},rhs_{};
    std::array<std::array<float,bands>,bands> gram_{};
    float ar_=0,smooth_=0,sourceF0_=0,targetF0_=0,quality_=0,warp_=1;
    float weight_=0,targetSum_=0,maxDb_=0;
    int decimation_=1,decCounter_=0,warm_=0,warmCount_=0,hop_=0,hopCount_=0;
    int write_=0,snapshot_=0,sample_=0,stage_=2,butterfly_=0,harmonic_=1,rows_=0;
    bool trusted_=false;Work work_=Work::idle;std::uint64_t accepted_=0;
};
}
