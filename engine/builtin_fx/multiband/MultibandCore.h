// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace armix::builtin_fx::multiband {
inline constexpr std::size_t bands=4;
inline constexpr double pi=3.14159265358979323846, k=1.4142135623730951;
enum class Detector : std::uint8_t { peak, rms };
struct Stage {
    double threshold=-24., ratio=2., knee=6., range=-12., attackMs=20., releaseMs=120.;
    bool enabled=true;
};
struct Band {
    Stage compressor{}, limiter{-3.,10.,2.,-60.,1.,80.,false};
    double makeupDb=0., mix=1., stereoLink=1.;
    Detector detector=Detector::peak;
    bool bypass=false, adaptive=false;
};
struct Settings {
    std::array<double,3> crossover{140.,2000.,10000.};
    std::array<Band,bands> band{};
    double inputDb=0.,outputDb=0.,mix=1.;
    bool bypass=false;
};
struct Meter {
    std::array<double,2> inputPeak{},outputPeak{};
    std::array<std::array<double,2>,bands> detectorPeak{},compressorGr{},limiterGr{},maxCompressorGr{};
    std::array<bool,2> inputClip{},outputClip{};
    std::uint64_t revision=0,samplePosition=0;
    double rate=0.,fxWet=1.,fxMix=1.;
    std::array<double,bands> bandWet{};
    bool bypass=false;
};
inline double dbGain(double db) noexcept {return std::pow(10.,db*.05);}
inline double levelDb(double x) noexcept {return 20.*std::log10(std::max(x,1.e-12));}
inline double gainLaw(double db,const Stage& s) noexcept {
    if(!s.enabled)return 0.;
    const double x=db-s.threshold, slope=1./s.ratio-1.;
    double g=0.;
    if(s.knee>0.&&x>-s.knee*.5&&x<s.knee*.5) {
        const double z=x+s.knee*.5;g=slope*z*z/(2.*s.knee);
    } else if(x>=s.knee*.5)g=slope*x;
    return std::clamp(g,s.range,0.);
}
namespace detail {
inline bool in(double x,double lo,double hi) noexcept {return std::isfinite(x)&&x>=lo&&x<=hi;}
inline bool valid(const Stage& s) noexcept {
    return in(s.threshold,-80.,0.)&&in(s.ratio,1.,100.)&&in(s.knee,0.,24.)&&
           in(s.range,-80.,0.)&&in(s.attackMs,.1,200.)&&in(s.releaseMs,5.,3000.);
}
inline double clean(double x) noexcept {return std::isfinite(x)?std::clamp(x,-1.e6,1.e6):0.;}
inline double zap(double x) noexcept {return std::abs(x)<1.e-28?0.:x;}
struct Coeff {
    double g=0.,a=1.,b=0.;
    void set(double v) noexcept {g=v;a=1./(1.+g*(g+k));b=g*a;}
};
struct Svf {
    double z1=0.,z2=0.;
    struct Output {double low,all;};
    Output run(double x,const Coeff& c) noexcept {
        const double v1=c.a*z1+c.b*(x-z2),v2=z2+c.g*v1;
        z1=zap(2.*v1-z1);z2=zap(2.*v2-z2);
        return {v2,x-2.*k*v1};
    }
};
// LR4 high = Butterworth allpass - cascaded Butterworth low.
// This identity reduces the number of integrators and makes each split sum
// to its phase reference even while coefficients are being interpolated.
struct Split {
    Svf first{},second{};
    std::array<double,2> run(double x,const Coeff& c) noexcept {
        const auto y=first.run(x,c);
        const double low=second.run(y.low,c).low;
        return {low,y.all-low};
    }
};
struct Tree {
    Split mid{},low{},high{};
    Svf compensateLow{},compensateHigh{};
    std::array<double,bands> run(double x,const std::array<Coeff,3>& c) noexcept {
        const auto m=mid.run(x,c[1]);
        const auto a=low.run(compensateLow.run(m[0],c[2]).all,c[0]);
        const auto b=high.run(compensateHigh.run(m[1],c[0]).all,c[2]);
        return {a[0],a[1],b[0],b[1]};
    }
};
struct Ramp {
    double v=0.,target=0.,step=0.;unsigned left=0;
    void reset(double x) noexcept {v=target=x;step=0.;left=0;}
    void aim(double x,unsigned n) noexcept {
        if(x==target)return;
        target=x;left=n;step=(target-v)/static_cast<double>(n);
    }
    double next() noexcept {if(left){if(--left)v+=step;else v=target;}return v;}
};
struct Timing {double attack=0.,release=0.,slowRelease=0.;};
inline double pole(double ms,double rate,unsigned q) noexcept {
    return std::exp(-static_cast<double>(q)/(rate*.001*ms));
}
struct Dynamics {
    double gr=0.,peak=0.,power=0.;
    Ramp gain{};
    void reset() noexcept {gr=peak=power=0.;gain.reset(1.);}
    void observe(double x,double rmsPole) noexcept {
        const double a=std::abs(x);peak=std::max(peak,a);
        power=zap(rmsPole*power+(1.-rmsPole)*a*a);
    }
    double detect(Detector d) const noexcept {return d==Detector::rms?std::sqrt(power):peak;}
    void update(double db,const Stage& s,const Timing& t,bool adaptive,unsigned q) noexcept {
        const double wanted=gainLaw(db,s);
        const double slow=std::clamp(-gr/12.,0.,1.);
        const double p=wanted<gr?t.attack:(adaptive?t.release+slow*(t.slowRelease-t.release):t.release);
        gr=zap(wanted+p*(gr-wanted));
        gain.aim(gr==0.?1.:dbGain(gr),q);
        peak=0.;
    }
};
}
class Core;
class Prepared {
    friend class Core;
    Settings settings_{};
    std::array<double,3> g_{};
    std::array<std::array<detail::Timing,2>,bands> timing_{};
    std::array<double,bands> makeup_{};
    double rate_=0.,rmsPole_=0.,input_=1.,output_=1.;
    unsigned quantum_=1,ramp_=1;
    std::uint64_t revision_=0;
};
class Core final {
public:
    static constexpr unsigned addedLatencySamples=0;
    static bool prepareSettings(const Settings& s,double rate,std::uint64_t revision,Prepared& out) noexcept {
        using detail::in;
        if(!in(rate,8000.,384000.)||!in(s.inputDb,-24.,24.)||!in(s.outputDb,-24.,24.)||!in(s.mix,0.,1.))return false;
        Prepared p;p.settings_=s;p.rate_=rate;p.revision_=revision;
        p.quantum_=std::clamp(static_cast<unsigned>(rate/12000.),1u,16u);
        p.ramp_=std::max(1u,static_cast<unsigned>(rate*.015));
        p.rmsPole_=detail::pole(10.,rate,1);p.input_=dbGain(s.inputDb);p.output_=dbGain(s.outputDb);
        double last=0.;
        for(std::size_t i=0;i<3;++i){
            const double f=s.crossover[i];
            if(!in(f,20.,rate*.45)||(i&&f<last*1.12))return false;
            p.g_[i]=std::tan(pi*f/rate);last=f;
        }
        for(std::size_t i=0;i<bands;++i){
            const auto& b=s.band[i];
            if(!detail::valid(b.compressor)||!detail::valid(b.limiter)||!in(b.makeupDb,-24.,24.)||
                !in(b.mix,0.,1.)||!in(b.stereoLink,0.,1.)||
                static_cast<unsigned>(b.detector)>static_cast<unsigned>(Detector::rms))return false;
            p.makeup_[i]=dbGain(b.makeupDb);
            for(std::size_t j=0;j<2;++j){
                const auto& st=j?b.limiter:b.compressor;
                p.timing_[i][j]={detail::pole(st.attackMs,rate,p.quantum_),
                    detail::pole(st.releaseMs,rate,p.quantum_),detail::pole(std::min(6000.,st.releaseMs*3.),rate,p.quantum_)};
            }
        }
        out=p;return true;
    }
    // Lifecycle: prepare before publication, then exclusively audio-owned apply/process/meter.
    bool prepare(const Prepared& p) noexcept {
        if(p.rate_<=0.)return false;
        *this=Core{};p_=p;ready_=true;meter_.rate=p.rate_;meter_.revision=p.revision_;
        for(std::size_t i=0;i<3;++i){freq_[i].reset(p.g_[i]);coeff_[i].set(p.g_[i]);}
        for(std::size_t i=0;i<bands;++i){
            bandWet_[i].reset(p.settings_.band[i].bypass?0.:p.settings_.band[i].mix);
            makeup_[i].reset(p.makeup_[i]);
            for(auto& ch:dynamics_[i])for(auto& stage:ch)stage.reset();
        }
        input_.reset(p.input_);output_.reset(p.output_);mix_.reset(p.settings_.mix);
        bypassWet_.reset(p.settings_.bypass?0.:1.);
        return true;
    }
    bool apply(const Prepared& p) noexcept {
        if(!ready_||p.rate_!=p_.rate_||p.revision_<=p_.revision_)return false;
        p_=p;
        for(std::size_t i=0;i<3;++i)freq_[i].aim(p.g_[i],p.ramp_);
        for(std::size_t i=0;i<bands;++i){
            bandWet_[i].aim(p.settings_.band[i].bypass?0.:p.settings_.band[i].mix,p.ramp_);
            makeup_[i].aim(p.makeup_[i],p.ramp_);
        }
        input_.aim(p.input_,p.ramp_);output_.aim(p.output_,p.ramp_);
        mix_.aim(p.settings_.mix,p.ramp_);bypassWet_.aim(p.settings_.bypass?0.:1.,p.ramp_);
        return true;
    }
    void resetHolds() noexcept {
        meter_.maxCompressorGr={};meter_.inputClip={};meter_.outputClip={};
    }
    void process(float* l,float* r,std::size_t n) noexcept {
        if(!ready_||!l||!r||l==r||!n)return;
        meter_.inputPeak={};meter_.outputPeak={};meter_.detectorPeak={};
        std::array<std::array<double,2>,bands> minimumGain{};
        for(auto& b:minimumGain)b.fill(1.);
        for(std::size_t sample=0;sample<n;++sample){
            const std::array<double,2> raw{detail::clean(l[sample]),detail::clean(r[sample])};
            const double in=input_.next(),out=output_.next(),mix=mix_.next(),wet=bypassWet_.next();
            for(std::size_t i=0;i<3;++i)if(freq_[i].left)coeff_[i].set(freq_[i].next());
            std::array<std::array<double,bands>,2> x{};
            std::array<double,2> phase{},sum{};
            for(std::size_t c=0;c<2;++c){
                const double v=raw[c]*in;x[c]=trees_[c].run(v,coeff_);
                meter_.inputPeak[c]=std::max(meter_.inputPeak[c],std::abs(v));
                meter_.inputClip[c]=meter_.inputClip[c]||std::abs(v)>=1.;
            }
            const bool tick=++positionInQuantum_>=p_.quantum_;
            for(std::size_t b=0;b<bands;++b){
                const auto& s=p_.settings_.band[b];
                const double bw=bandWet_[b].next(),mk=makeup_[b].next();
                auto& d=dynamics_[b];std::array<double,2> post{};
                for(std::size_t c=0;c<2;++c){
                    phase[c]+=x[c][b];
                    meter_.detectorPeak[b][c]=std::max(meter_.detectorPeak[b][c],std::abs(x[c][b]));
                    d[c][0].observe(x[c][b],p_.rmsPole_);
                }
                if(tick)updateStage(d,0,s.compressor,s.detector,s.stereoLink,s.adaptive,p_.timing_[b][0]);
                for(std::size_t c=0;c<2;++c){
                    post[c]=x[c][b]*d[c][0].gain.next()*mk;
                    d[c][1].observe(post[c],p_.rmsPole_);
                }
                if(tick)updateStage(d,1,s.limiter,Detector::peak,s.stereoLink,false,p_.timing_[b][1]);
                for(std::size_t c=0;c<2;++c){
                    const double y=post[c]*d[c][1].gain.next();
                    sum[c]+=x[c][b]+bw*(y-x[c][b]);
                    if(wet>0.&&mix>0.&&bw>0.)minimumGain[b][c]=std::min(minimumGain[b][c],d[c][0].gain.v);
                }
            }
            if(tick)positionInQuantum_=0;
            for(std::size_t c=0;c<2;++c){
                // FX mix is phase-matched; fully bypassed output is original PCM.
                const double processed=(phase[c]+mix*(sum[c]-phase[c]))*out;
                const double y=detail::clean(raw[c]+wet*(processed-raw[c]));
                meter_.outputPeak[c]=std::max(meter_.outputPeak[c],std::abs(y));
                meter_.outputClip[c]=meter_.outputClip[c]||std::abs(y)>=1.;
                (c?r:l)[sample]=static_cast<float>(y);
            }
        }
        for(std::size_t b=0;b<bands;++b)for(std::size_t c=0;c<2;++c){
            const bool audible=bypassWet_.v>0.&&mix_.v>0.&&bandWet_[b].v>0.;
            meter_.compressorGr[b][c]=audible?levelDb(dynamics_[b][c][0].gain.v):0.;
            meter_.limiterGr[b][c]=audible?levelDb(dynamics_[b][c][1].gain.v):0.;
            meter_.maxCompressorGr[b][c]=std::min(meter_.maxCompressorGr[b][c],levelDb(minimumGain[b][c]));
        }
        meter_.revision=p_.revision_;meter_.samplePosition+=n;meter_.bypass=p_.settings_.bypass;
        meter_.fxWet=bypassWet_.v;meter_.fxMix=mix_.v;
        for(std::size_t b=0;b<bands;++b)meter_.bandWet[b]=bandWet_[b].v;
    }
    const Meter& meter() const noexcept {return meter_;}
    const Settings& settings() const noexcept {return p_.settings_;}
private:
    using StereoDynamics=std::array<std::array<detail::Dynamics,2>,2>;
    void updateStage(StereoDynamics& d,std::size_t j,const Stage& s,Detector detector,
                     double link,bool adaptive,const detail::Timing& timing) noexcept {
        if(!s.enabled){
            for(auto& ch:d)ch[j].update(-240.,s,timing,adaptive,p_.quantum_);
            return;
        }
        const double a=levelDb(d[0][j].detect(detector)),b=levelDb(d[1][j].detect(detector));
        const double mx=std::max(a,b);
        d[0][j].update(a+link*(mx-a),s,timing,adaptive,p_.quantum_);
        d[1][j].update(b+link*(mx-b),s,timing,adaptive,p_.quantum_);
    }
    Prepared p_{};Meter meter_{};bool ready_=false;unsigned positionInQuantum_=0;
    std::array<detail::Tree,2> trees_{};
    std::array<detail::Coeff,3> coeff_{};
    std::array<detail::Ramp,3> freq_{};
    std::array<StereoDynamics,bands> dynamics_{};
    std::array<detail::Ramp,bands> bandWet_{},makeup_{};
    detail::Ramp input_{},output_{},mix_{},bypassWet_{};
};
} // namespace armix::builtin_fx::multiband
