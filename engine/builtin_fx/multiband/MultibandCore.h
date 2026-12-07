// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MultibandSpectrum.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace armix::builtin_fx::multiband {
inline constexpr std::size_t bands=4;
inline constexpr double pi=3.14159265358979323846, k=1.4142135623730951;
enum class Detector : std::uint8_t { peak, rms, envelope };
struct Stage {
    double threshold=-24., ratio=2., knee=6., range=-12., attackMs=20., releaseMs=120.;
    bool enabled=true;
    bool operator==(const Stage&) const = default;
};
struct Band {
    Stage compressor{}, limiter{-3.,10.,2.,-60.,1.,80.,false};
    double makeupDb=0., mix=1., stereoLink=1.;
    Detector detector=Detector::peak;
    bool bypass=false, adaptive=false, autoMakeup=false;
    bool operator==(const Band&) const = default;
};
struct Settings {
    std::array<double,3> crossover{140.,2000.,10000.};
    std::array<Band,bands> band{};
    double inputDb=0.,outputDb=0.,mix=1.;
    bool bypass=false;
    bool midSide=false,inputLinked=true,outputLinked=true;
    double inputRightDb=0.,outputRightDb=0.;
    std::uint8_t splitMask=7; // adjacent boundary bits; four fixed phase-matched analysis slices
    std::uint8_t soloMask=0; // explicit transient program audition; never persisted
    bool operator==(const Settings&) const = default;
};
inline constexpr std::uint8_t rootMask(std::uint8_t mask) noexcept {return std::uint8_t(1u|(mask<<1));}
inline constexpr bool activeBand(std::uint8_t mask,std::size_t i) noexcept {return i<bands&&(rootMask(mask)&(1u<<i));}
inline constexpr std::size_t bandRoot(std::uint8_t mask,std::size_t i) noexcept {while(i&&!activeBand(mask,i))--i;return i;}
inline constexpr std::size_t bandEnd(std::uint8_t mask,std::size_t i) noexcept {while(i+1<bands&&!activeBand(mask,i+1))++i;return i;}
inline constexpr unsigned bandCount(std::uint8_t mask) noexcept {return 1u+unsigned((mask&1u)!=0)+unsigned((mask&2u)!=0)+unsigned((mask&4u)!=0);}
struct Meter {
    std::array<double,2> inputPeak{},outputPeak{},inputPower{},outputPower{};
    std::uint64_t frames=0;
    std::array<std::array<double,2>,bands> detectorPeak{},compressorGr{},limiterGr{},maxCompressorGr{};
    std::array<bool,2> inputClip{},outputClip{};
    std::uint64_t revision=0,samplePosition=0;
    double rate=0.,fxWet=1.,fxMix=1.;
    std::array<double,bands> bandWet{};
    bool bypass=false;
    std::uint8_t activeSplitMask=7;
    double topologyWet=1.;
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
// Conservative curve-based makeup, not a signal-following AGC. Manual makeup
// remains an independent offset; neutral/disabled dynamics add no gain.
inline double autoMakeupDb(const Band& b) noexcept {
    return b.autoMakeup?std::clamp(-.5*gainLaw(-12.,b.compressor),0.,6.):0.;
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
inline double smooth(double t) noexcept {return t*t*(3.-2.*t);}
struct Dynamics {
    double gr=0.,peak=0.,power=0.,heldPeak=0.,envelope=0.;
    unsigned holdLeft=0;
    Ramp gain{};
    void reset() noexcept {gr=peak=power=heldPeak=envelope=0.;holdLeft=0;gain.reset(1.);}
    void observe(double x,double rmsPole,double envAttack=0.,double envRelease=0.) noexcept {
        const double a=std::abs(x);peak=std::max(peak,a);
        power=zap(rmsPole*power+(1.-rmsPole)*a*a);
        if(envRelease>0.){const double p=a>envelope?envAttack:envRelease;envelope=zap(a+p*(envelope-a));}
    }
    double detect(Detector d,unsigned holdQuanta) noexcept {
        // Retain a crest for roughly a half period at the band lower edge.
        // Suppress LF audio-cycle gain modulation at fast release; new crests
        // still arrive immediately, with no sample delay or lookahead.
        if(peak>=heldPeak*(1.-1.e-7)||!holdLeft){heldPeak=peak;holdLeft=holdQuanta;}
        else --holdLeft;
        return d==Detector::rms?std::sqrt(power):d==Detector::envelope?envelope:heldPeak;
    }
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
    std::array<unsigned,bands> peakHold_{};
    double rate_=0.,rmsPole_=0.,envAttack_=0.,envRelease_=0.,input_=1.,output_=1.,inputRight_=1.,outputRight_=1.;
    unsigned quantum_=1,ramp_=1;
    std::uint64_t revision_=0;
};
class Core final {
public:
    static constexpr unsigned addedLatencySamples=0;
    static bool prepareSettings(const Settings& s,double rate,std::uint64_t revision,Prepared& out) noexcept {
        using detail::in;
        if(!in(rate,8000.,384000.)||!in(s.inputDb,-24.,24.)||!in(s.outputDb,-24.,24.)||!in(s.inputRightDb,-24.,24.)||!in(s.outputRightDb,-24.,24.)||!in(s.mix,0.,1.)||s.splitMask>7u||(s.soloMask&~rootMask(s.splitMask))!=0||!revision)return false;
        Prepared p;p.settings_=s;p.rate_=rate;p.revision_=revision;
        p.quantum_=std::clamp(static_cast<unsigned>(rate/12000.),1u,16u);
        p.ramp_=std::max(1u,static_cast<unsigned>(rate*.015));
        p.rmsPole_=detail::pole(10.,rate,1);p.envAttack_=detail::pole(5.,rate,1);p.envRelease_=detail::pole(50.,rate,1);
        p.input_=dbGain(s.inputDb);p.output_=dbGain(s.outputDb);
        p.inputRight_=dbGain(s.inputLinked?s.inputDb:s.inputRightDb);p.outputRight_=dbGain(s.outputLinked?s.outputDb:s.outputRightDb);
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
                static_cast<unsigned>(b.detector)>static_cast<unsigned>(Detector::envelope))return false;
            p.makeup_[i]=dbGain(std::clamp(b.makeupDb+autoMakeupDb(b),-24.,24.));
            const double bottom=i?s.crossover[i-1]:20.;
            const double holdSeconds=std::clamp(.5/bottom,.00025,.025);
            p.peakHold_[i]=static_cast<unsigned>(std::ceil(holdSeconds*rate/p.quantum_))+1u;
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
            audition_[i].reset(!p.settings_.soloMask||(p.settings_.soloMask&(1u<<i))?1.:0.);
            stageWet_[i][0].reset(p.settings_.band[i].compressor.enabled?1.:0.);
            stageWet_[i][1].reset(p.settings_.band[i].limiter.enabled?1.:0.);
            for(auto& ch:dynamics_[i])for(auto& stage:ch)stage.reset();
        }
        input_.reset(p.input_);output_.reset(p.output_);inputRight_.reset(p.inputRight_);outputRight_.reset(p.outputRight_);mix_.reset(p.settings_.mix);
        basis_.reset(p.settings_.midSide?pi*.25:0.);
        bypassWet_.reset(p.settings_.bypass?0.:1.);activeMask_=p.settings_.splitMask;topologyWet_.reset(1.);meter_.activeSplitMask=activeMask_;
        return true;
    }
    bool apply(const Prepared& p) noexcept {
        if(!ready_||p.rate_!=p_.rate_||p.revision_<=p_.revision_)return false;
        p_=p;
        topologyWet_.aim(activeMask_==p.settings_.splitMask?1.:0.,p.ramp_);
        for(std::size_t i=0;i<3;++i)freq_[i].aim(p.g_[i],2u*p.ramp_);
        for(std::size_t i=0;i<bands;++i){
            bandWet_[i].aim(p.settings_.band[i].bypass?0.:p.settings_.band[i].mix,p.ramp_);
            makeup_[i].aim(p.makeup_[i],p.ramp_);
            audition_[i].aim(!p.settings_.soloMask||(p.settings_.soloMask&(1u<<i))?1.:0.,p.ramp_);
            stageWet_[i][0].aim(p.settings_.band[i].compressor.enabled?1.:0.,p.ramp_);
            stageWet_[i][1].aim(p.settings_.band[i].limiter.enabled?1.:0.,p.ramp_);
        }
        input_.aim(p.input_,p.ramp_);output_.aim(p.output_,p.ramp_);inputRight_.aim(p.inputRight_,p.ramp_);outputRight_.aim(p.outputRight_,p.ramp_);
        basis_.aim(p.settings_.midSide?pi*.25:0.,2u*p.ramp_);
        mix_.aim(p.settings_.mix,p.ramp_);bypassWet_.aim(p.settings_.bypass?0.:1.,p.ramp_);
        return true;
    }
    void resetHolds() noexcept {
        meter_.maxCompressorGr={};meter_.inputClip={};meter_.outputClip={};
    }
    bool fullyBypassed() const noexcept {return bypassWet_.v==0.&&bypassWet_.target==0.;}
    void process(float* l,float* r,std::size_t n,SpectrumCapture* spectrum=nullptr,bool hostDry=false) noexcept {
        if(!ready_||!l||!r||l==r||!n)return;
        meter_.inputPeak={};meter_.outputPeak={};meter_.detectorPeak={};
        meter_.inputPower={};meter_.outputPower={};meter_.frames=n;
        std::array<std::array<double,2>,bands> minimumGain{};
        for(auto& b:minimumGain)b.fill(1.);
        for(std::size_t sample=0;sample<n;++sample){
            const std::array<double,2> raw{detail::clean(l[sample]),detail::clean(r[sample])};
            const double in=input_.next(),out=output_.next(),inR=inputRight_.next(),outR=outputRight_.next(),mix=mix_.next(),wet=detail::smooth(bypassWet_.next());
            const double topology=detail::smooth(topologyWet_.next());
            if(topologyWet_.v==0.&&activeMask_!=p_.settings_.splitMask){
                const auto previous=activeMask_;activeMask_=p_.settings_.splitMask;
                for(std::size_t b=0;b<bands;++b)if(activeBand(activeMask_,b)&&(!activeBand(previous,b)||bandEnd(previous,b)!=bandEnd(activeMask_,b))){
                    for(auto& channel:dynamics_[b])for(auto& stage:channel)stage.reset();
                    meter_.maxCompressorGr[b]={};
                }
                topologyWet_.aim(1.,p_.ramp_);
            }
            const double angle=basis_.next();const bool rotated=angle!=0.;
            const double cs=angle==0.?1.:angle==pi*.25?1./k:std::cos(angle),sn=angle==0.?0.:angle==pi*.25?1./k:std::sin(angle);
            for(std::size_t i=0;i<3;++i)if(freq_[i].left)coeff_[i].set(freq_[i].next());
            std::array<std::array<double,bands>,2> x{};
            std::array<double,2> phase{},sum{},pre{},postTap{},fullPhase{};
            for(std::size_t c=0;c<2;++c){
                const double v=raw[c]*(c?inR:in);x[c]=trees_[c].run(v,coeff_);
                pre[c]=(hostDry||wet==0.)?raw[c]:v;
                meter_.inputPeak[c]=std::max(meter_.inputPeak[c],std::abs(pre[c]));
                meter_.inputPower[c]+=pre[c]*pre[c];
                meter_.inputClip[c]=meter_.inputClip[c]||std::abs(pre[c])>=1.;
            }
            // Merge neighboring LR4 slices before detection and processing, so
            // a merged group has one genuine detector and gain law, not bypassed bands.
            // Keep all filter histories warm and the exact phase reference available.
            if(topology!=1.)for(std::size_t ch=0;ch<2;++ch)for(double sample:x[ch])fullPhase[ch]+=sample;
            if(activeMask_!=7)for(std::size_t b=1;b<bands;++b)if(!activeBand(activeMask_,b)){
                const auto root=bandRoot(activeMask_,b);for(auto& channel:x){channel[root]+=channel[b];channel[b]=0.;}
            }
            // Rotate phase-aligned band samples, not filter histories. Inverse
            // rotation after dynamics preserves the physical L/R output basis.
            if(rotated)for(std::size_t b=0;b<bands;++b){const double left=x[0][b],right=x[1][b];x[0][b]=cs*left+sn*right;x[1][b]=cs*right-sn*left;}
            const bool tick=++positionInQuantum_>=p_.quantum_;
            for(std::size_t b=0;b<bands;++b){
                const auto& s=p_.settings_.band[b];
                const double bw=bandWet_[b].next(),mk=makeup_[b].next(),audition=detail::smooth(audition_[b].next());
                const double cw=detail::smooth(stageWet_[b][0].next()),lw=detail::smooth(stageWet_[b][1].next());
                if(!activeBand(activeMask_,b))continue;
                auto& d=dynamics_[b];std::array<double,2> post{};
                for(std::size_t c=0;c<2;++c){
                    phase[c]+=audition*x[c][b];
                    meter_.detectorPeak[b][c]=std::max(meter_.detectorPeak[b][c],std::abs(x[c][b]));
                    d[c][0].observe(x[c][b],p_.rmsPole_,p_.envAttack_,p_.envRelease_);
                }
                if(tick)updateStage(d,0,s.compressor,s.detector,s.stereoLink,s.adaptive,p_.timing_[b][0],p_.peakHold_[b]);
                for(std::size_t c=0;c<2;++c){
                    post[c]=x[c][b]*(1.+cw*(d[c][0].gain.next()-1.))*mk;
                    d[c][1].observe(post[c],p_.rmsPole_);
                }
                if(tick)updateStage(d,1,s.limiter,Detector::peak,s.stereoLink,false,p_.timing_[b][1],p_.peakHold_[b]);
                for(std::size_t c=0;c<2;++c){
                    const double y=post[c]*(1.+lw*(d[c][1].gain.next()-1.));
                    sum[c]+=audition*(x[c][b]+bw*(y-x[c][b]));
                    if(!hostDry&&wet>0.&&mix>0.&&topology>0.&&bw>0.&&audition>0.)
                        minimumGain[b][c]=std::min(minimumGain[b][c],1.+cw*(d[c][0].gain.v-1.));
                }
            }
            if(tick)positionInQuantum_=0;
            if(rotated){const auto ph=phase,su=sum;phase={cs*ph[0]-sn*ph[1],sn*ph[0]+cs*ph[1]};sum={cs*su[0]-sn*su[1],sn*su[0]+cs*su[1]};}
            for(std::size_t c=0;c<2;++c){
                // FX mix is phase-matched; fully bypassed output is original PCM.
                const double reference=topology==1.?phase[c]:fullPhase[c]+topology*(phase[c]-fullPhase[c]);
                const double processed=(reference+mix*topology*(sum[c]-phase[c]))*(c?outR:out);
                const double y=detail::clean(raw[c]+wet*(processed-raw[c]));
                postTap[c]=hostDry?raw[c]:y;
                meter_.outputPeak[c]=std::max(meter_.outputPeak[c],std::abs(postTap[c]));
                meter_.outputPower[c]+=postTap[c]*postTap[c];
                meter_.outputClip[c]=meter_.outputClip[c]||std::abs(postTap[c])>=1.;
                (c?r:l)[sample]=static_cast<float>(y);
            }
            if(spectrum)spectrum->observe(pre,postTap);
        }
        for(std::size_t b=0;b<bands;++b)for(std::size_t c=0;c<2;++c){
            const bool audible=activeBand(activeMask_,b)&&!hostDry&&bypassWet_.v>0.&&mix_.v>0.&&topologyWet_.v>0.&&bandWet_[b].v>0.&&audition_[b].v>0.;
            meter_.compressorGr[b][c]=audible?levelDb(1.+detail::smooth(stageWet_[b][0].v)*(dynamics_[b][c][0].gain.v-1.)):0.;
            meter_.limiterGr[b][c]=audible?levelDb(1.+detail::smooth(stageWet_[b][1].v)*(dynamics_[b][c][1].gain.v-1.)):0.;
            meter_.maxCompressorGr[b][c]=std::min(meter_.maxCompressorGr[b][c],levelDb(minimumGain[b][c]));
        }
        meter_.revision=p_.revision_;meter_.samplePosition+=n;meter_.bypass=hostDry||fullyBypassed();
        meter_.fxWet=hostDry?0.:detail::smooth(bypassWet_.v);meter_.fxMix=mix_.v;meter_.activeSplitMask=activeMask_;meter_.topologyWet=detail::smooth(topologyWet_.v);
        for(std::size_t b=0;b<bands;++b)meter_.bandWet[b]=activeBand(activeMask_,b)?bandWet_[b].v*meter_.topologyWet:0.;
    }
    const Meter& meter() const noexcept {return meter_;}
    const Settings& settings() const noexcept {return p_.settings_;}
private:
    using StereoDynamics=std::array<std::array<detail::Dynamics,2>,2>;
    void updateStage(StereoDynamics& d,std::size_t j,const Stage& s,Detector detector,
                     double link,bool adaptive,const detail::Timing& timing,unsigned hold) noexcept {
        const double va=d[0][j].detect(detector,hold),vb=d[1][j].detect(detector,hold);
        if(!s.enabled){
            for(auto& ch:d)ch[j].update(-240.,s,timing,adaptive,p_.quantum_);
            return;
        }
        const double a=levelDb(va),b=levelDb(vb);
        const double mx=std::max(a,b);
        d[0][j].update(a+link*(mx-a),s,timing,adaptive,p_.quantum_);
        d[1][j].update(b+link*(mx-b),s,timing,adaptive,p_.quantum_);
    }
    Prepared p_{};Meter meter_{};bool ready_=false;unsigned positionInQuantum_=0;
    std::array<detail::Tree,2> trees_{};
    std::array<detail::Coeff,3> coeff_{};
    std::array<detail::Ramp,3> freq_{};
    std::array<StereoDynamics,bands> dynamics_{};
    std::array<detail::Ramp,bands> bandWet_{},makeup_{},audition_{};
    std::array<std::array<detail::Ramp,2>,bands> stageWet_{};
    detail::Ramp input_{},output_{},inputRight_{},outputRight_{},basis_{},mix_{},bypassWet_{},topologyWet_{};
    std::uint8_t activeMask_=7;
};
} // namespace armix::builtin_fx::multiband
