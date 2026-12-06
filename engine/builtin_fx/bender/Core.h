// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstddef>

namespace arsonmix::bender {
struct Parameters {
    float pitch=0, formant=0, mix=1;
    int flattenNote=50;
    bool flatten=false;
    bool valid() const noexcept {
        return std::isfinite(pitch)&&std::abs(pitch)<=12&&std::isfinite(formant)&&
            std::abs(formant)<=12&&std::isfinite(mix)&&mix>=0&&mix<=1&&flattenNote>=36&&flattenNote<=59;
    }
};
// One AUDIO owner. Causal cycle model; no PCM delay line in the output path.
// Model acquisition/age is NOT zero: expose it separately from transport delay.
class Core final {
    static constexpr int N=256, H=2048, D=256;
    static constexpr float pi=3.14159265358979323846f;
    using C=std::complex<float>;
    std::array<float,H> history_{};
    std::array<float,D> detector_{},frame_{},scores_{};
    std::array<float,N> cycle_{},previous_{},sourceCycle_{},capture_{};
    std::array<C,N> spectrum_{},roots_{};
    std::array<float,N/2+1> envelope_{}, logMagnitude_{};
    Parameters params_{};
    float rate_=0, dr_=0, invRate_=0, f0_=0, confidence_=0, sourcePhase_=0, phase_=0;
    float pitchRatio_=1,formantRatio_=1,pitchTarget_=1,formantTarget_=1,flatHz_=0;
    float mix_=1,transform_=0,voiced_=0,cycleFade_=1,energy_=0,cycleEnergy_=0;
    float alpha_=0,voiceAttack_=0,voiceRelease_=0,cycleStep_=0,loA_=0,envA_=0;
    float decSum_=0,decLP_=0;
    // Separate per-band periodicity analysis from excitation synthesis. The
    // delayed band signal is used only as an energy/correlation observation.
    static constexpr int Bands=6;
    struct Filter {
        float b0=0,b1=0,b2=0,a1=0,a2=0,z1=0,z2=0;
        float tick(float x) noexcept {const float y=b0*x+z1;z1=b1*x-a1*y+z2;z2=b2*x-a2*y;return y;}
        void prepare(float rate,float hz,int kind) noexcept {
            const float w=2*pi*hz/rate,c=std::cos(w),a=std::sin(w)*.70710678f,inv=1/(1+a);
            a1=-2*c*inv;a2=(1-a)*inv;
            if(kind==0){b0=(1-c)*.5f*inv;b1=2*b0;b2=b0;}
            else if(kind==1){b0=a*inv;b1=0;b2=-b0;}
            else {b0=(1+c)*.5f*inv;b1=-2*b0;b2=b0;}
        }
    };
    struct NoiseBand {
        Filter input,output;
        float energy=0,delayedEnergy=0,cross=0,noiseEnergy=0,gain=0;
    };
    std::array<NoiseBand,Bands> bands_{};
    // Only upper bands need period history; the three lowest are governed by voicing.
    std::array<std::array<float,H>,Bands-3> bandHistory_{};
    unsigned pos_=0,seen_=0,dp_=0,ds_=0,noise_=0x92d68ca2u,lockSample_=0,age_=0,firstCycleSample_=0,firstSettledSample_=0;
    int dec_=1,dc_=0,minLag_=0,maxLag_=0,lag_=0,window_=0,wait_=0;
    int scanFirst_=0, scanLast_=0, misses_=0;
    unsigned scans_=0;
    bool forceGlobal_=false;
    bool localScan_=false, refreshCycle_=false;
    unsigned snapshotSample_=0, observationSample_=0, acceptedSample_=0;
    float observationHz_=0, slope_=0;
    float periodCross_=0,periodCurrent_=0,periodPrevious_=0,periodEvidence_=0,evidenceA_=0;
    bool ready_=false,haveCycle_=false;
    static float step(float v,float t,float a) noexcept {return v+(t-v)*a;}
    static float fadeWeight(float t) noexcept {return t*t*(3-2*t);}
    static float parameterStep(float v,float t,float a) noexcept {return std::abs(v-t)<1e-6f?t:step(v,t,a);}
    static float finite(float x) noexcept {return std::isfinite(x)?std::clamp(x,-8.f,8.f):0.f;}
    float past(float delay) const noexcept {
        const auto i=unsigned(delay); const float f=delay-float(i);
        const auto a=history_[(pos_-1-i)&(H-1)], b=history_[(pos_-2-i)&(H-1)];
        return a+(b-a)*f;
    }
    void fft(bool inverse) noexcept {
        for(unsigned i=1,j=0;i<N;++i){unsigned bit=N/2;for(;j&bit;bit>>=1)j^=bit;j^=bit;if(i<j)std::swap(spectrum_[i],spectrum_[j]);}
        for(int len=2;len<=N;len*=2)for(int i=0;i<N;i+=len)for(int j=0;j<len/2;++j){
            auto w=roots_[j*N/len];if(inverse)w=std::conj(w);
            const auto a=spectrum_[i+j],b=spectrum_[i+j+len/2]*w;
            spectrum_[i+j]=a+b;spectrum_[i+j+len/2]=a-b;
        }
    }
    // Independent recent periodicity evidence, computed at detector rate.
    // It may support a short synthesis bridge; it never grants a pitch lock.
    void observePeriodEvidence() noexcept {
        if(f0_<=0)return;
        const float d=dr_/f0_;const unsigned whole=unsigned(d);const float frac=d-whole;
        if(ds_<=whole+2)return;
        const unsigned at=dp_-1;const float u=detector_[at&(D-1)],a=detector_[(at-whole)&(D-1)],b=detector_[(at-whole-1)&(D-1)];
        const float v=a+(b-a)*frac;
        periodCross_=step(periodCross_,u*v,evidenceA_);
        periodCurrent_=step(periodCurrent_,u*u,evidenceA_);
        periodPrevious_=step(periodPrevious_,v*v,evidenceA_);
        periodEvidence_=std::clamp(2*periodCross_/(periodCurrent_+periodPrevious_+1e-12f),0.f,1.f);
    }
    float modelVoicingTarget() const noexcept {
        if(!haveCycle_||energy_<=1e-8f)return 0;
        if(confidence_>.78f)return 1;
        if(pos_-acceptedSample_>=unsigned(rate_*.025f))return 0;
        return std::clamp((periodEvidence_-.68f)/.22f,0.f,1.f);
    }
    void detect(float x) noexcept {
        decLP_=step(decLP_,x,loA_);decSum_+=decLP_;
        if(++dc_!=dec_)return;
        detector_[dp_++&(D-1)]=decSum_/float(dec_);dc_=0;decSum_=0;ds_=std::min(ds_+1,unsigned(D));
        observePeriodEvidence();
        if(wait_>0){--wait_;return;}
        if(lag_==0){
            // A short causal window follows the period; longer lags become
            // available as history fills. Local scans reduce tracking age.
            const int available=int(ds_);
            maxLag_=std::min(int(std::ceil(dr_/65.f))+1,available-24);
            if(maxLag_<minLag_+3)return;
            localScan_=!forceGlobal_ && confidence_>.78f && (++scans_%5)!=0;
            forceGlobal_=false;
            const int center=f0_>0?int(dr_/f0_+.5f):0;
            const int radius=std::max(3,center/8);
            scanFirst_=localScan_?std::max(minLag_,center-radius):minLag_;
            scanLast_=localScan_?std::min(maxLag_,center+radius):maxLag_;
            if(scanLast_-scanFirst_<3){localScan_=false;scanFirst_=minLag_;scanLast_=maxLag_;}
            window_=std::min(localScan_?std::clamp(center,40,64):84,available-scanLast_);
            const int end=window_+scanLast_;
            for(int i=0;i<end;++i)frame_[i]=detector_[(dp_-unsigned(end)+unsigned(i))&(D-1)];
            snapshotSample_=pos_;lag_=scanFirst_;
        }
        const int end=window_+scanLast_;
        for(int work=0;work<8&&lag_<=scanLast_;++work,++lag_){
            // Compare enough of each cycle to reject partial-wave coincidences.
            const int n=window_;
            float ab=0,aa=0,bb=0;
            for(int i=end-n;i<end;i+=2){const float a=frame_[i],b=frame_[i-lag_];ab+=a*b;aa+=a*a;bb+=b*b;}
            scores_[lag_]=aa>1e-7f&&bb>1e-7f?ab/std::sqrt(aa*bb):0.f;
        }
        if(lag_<=scanLast_)return;
        // Warm reacquisition may use a shorter overlap, but only near a recent
        // accepted observation. The new pitch still has to pass fractional-lag
        // rejection; no prior pitch is forced onto a returning vowel.
        const bool warm=haveCycle_&&pos_-acceptedSample_<unsigned(rate_*.160f);
        const float best=*std::max_element(scores_.begin()+scanFirst_,scores_.begin()+scanLast_+1);
        float candidate=0,q=0;
        for(int i=scanFirst_+1;i<scanLast_;++i){const float a=scores_[i-1],b=scores_[i],c=scores_[i+1];
            if(b<.70f||b<a||b<=c)continue;
            const float off=std::clamp(.5f*(a-c)/(a-2*b+c),-.5f,.5f);
            const float peak=std::min(1.f,b-.25f*(a-c)*off);
            if(peak<best*.91f||peak<(confidence_>.78f?.82f:warm?.86f:.965f))continue;
            float hz=dr_/(i+off);
            if(hz<63.f||hz>960.f)continue;
            // At short periods decimated parabolic interpolation is biased
            // by upper harmonics. Refine near the candidate in source samples.
            if(hz>500.f){
                const float guess=rate_/hz, increment=float(dec_)*.5f;
                const int count=std::min(48,int(guess));
                if(seen_>=unsigned(2*guess+2*dec_+4)){
                    auto correlation=[&](float period){
                        float ab=0,aa=0,bb=0;
                        for(int j=0;j<count;++j){const float t=float(j)*guess/count,u=past(t),v=past(t+period);ab+=u*v;aa+=u*u;bb+=v*v;}
                        return 2*ab/(aa+bb+1e-12f);
                    };
                    std::array<float,5> value{};int bestIndex=0;
                    for(int j=0;j<5;++j){value[j]=correlation(guess+(j-2)*increment);if(value[j]>value[bestIndex])bestIndex=j;}
                    float correction=0;
                    if(bestIndex>0&&bestIndex<4){const float a=value[bestIndex-1],b=value[bestIndex],c=value[bestIndex+1];if(b>a||b>c)correction=std::clamp(.5f*(a-c)/(a-2*b+c),-.5f,.5f);}
                    hz=rate_/(guess+(bestIndex-2+correction)*increment);
                }
            }
            // Refine the fractional lag against the same source-time window
            // at full sample rate. Fixed number of observations, no new history.
            if(confidence_>.78f&&periodEvidence_>0.98f&&std::abs(slope_)*rate_>.20f*f0_&&hz<=500.f){
                const float guess=rate_/hz,inc=float(dec_)*.5f;
                const float offset=float(pos_-snapshotSample_);
                const float width=float(window_*dec_);
                const float support=offset+width+guess+2*dec_+4;
                if(float(seen_)>support&&support<H-2){
                    auto corr=[&](float period){float ab=0,aa=0,bb=0;for(int j=0;j<48;++j){float t=offset+width*j/48.f;float u=past(t),v=past(t+period);ab+=u*v;aa+=u*u;bb+=v*v;}return ab/std::sqrt(aa*bb+1e-12f);};
                    float a=corr(guess-inc),b=corr(guess),c=corr(guess+inc);
                    const float den=a-2*b+c;
                    if(den<-1e-6f)hz=rate_/(guess+std::clamp(.5f*(a-c)/den,-1.f,1.f)*inc);
                }
            }
            if(hz<64.f||hz>915.f)continue;
            if(confidence_<=.78f){
                // Verify against fresh independent overlap. For connected phonemes
                // use the latest period instead of averaging preceding noise.
                // Cold acquisition retains the original longer verification.
                const float period=dr_/hz;
                const int n=std::min(int(ds_)-int(period)-2,warm?std::max(24,int(period)):std::max(48,2*int(period)));
                if(n<24)continue;
                auto overlap=[&](float delay){
                    const unsigned whole=unsigned(delay);const float fraction=delay-whole;
                    float ab=0,aa=0,bb=0,ma=0,mb=0;
                    for(int j=0;j<n;++j){
                        const unsigned at=dp_-1-unsigned(j);const float u=detector_[at&(D-1)];
                        const float d=detector_[(at-whole)&(D-1)],e=detector_[(at-whole-1)&(D-1)];
                        const float v=d+(e-d)*fraction;ab+=u*v;aa+=u*u;bb+=v*v;ma+=u;mb+=v;
                    }
                    ab-=ma*mb/n;aa-=ma*ma/n;bb-=mb*mb/n;
                    return aa>1e-7f&&bb>1e-7f?2*ab/(aa+bb):0.f;
                };
                const float verified=overlap(period);
                if(verified<(warm?.88f:.90f)||verified<std::max(overlap(period*.5f),overlap(period*.75f))+.04f)continue;
            }
            candidate=std::clamp(hz,65.f,900.f);q=peak;break;
        }
        if(candidate>0){
            // Timestamp the midpoint of the two compared source windows.
            const unsigned stamp=snapshotSample_-unsigned((window_+dr_/candidate)*.5f*dec_);
            const unsigned delta=stamp-observationSample_;
            if(observationHz_>0&&delta>0&&delta<unsigned(rate_*.04f)&&std::abs(candidate-observationHz_)<.12f*observationHz_){
                const float limit=candidate/(rate_*.06f);
                const float velocity=std::clamp((candidate-observationHz_)/float(delta),-limit,limit);
                slope_=step(slope_,velocity,.45f);
            }else slope_=0;
            observationHz_=candidate;observationSample_=stamp;
            f0_=candidate;
            if(confidence_<=.78f||!haveCycle_)refreshCycle_=true;
            confidence_=q;acceptedSample_=pos_;misses_=0;if(lockSample_==0)lockSample_=seen_;
        }else if(localScan_){forceGlobal_=true;}
        else {misses_=std::min(2,misses_+1);if(misses_==2)confidence_=0;}
        lag_=0;wait_=forceGlobal_?0:localScan_?std::max(1,int(dr_*.0005f)):std::max(1,int(dr_*.00075f));
    }

    float env(float i) const noexcept {
        i=std::clamp(i,1.f,float(N/2-1));const int k=int(i);return envelope_[k]+(envelope_[k+1]-envelope_[k])*(i-k);
    }
    void rebuild(float period,float targetHz) noexcept {
        // Capture the most recent complete source cycle, phase-aligned at the wrap.
        if(seen_<unsigned(period+3))return;
        float sourceEnergy=0;
        for(int i=0;i<N;++i){const float x=past(period*(1-float(i)/N));capture_[i]=x;sourceEnergy+=x*x;}
        // Bounded cyclic phase alignment before envelope transformation. This
        // prevents two adjacent models with different origins from cancelling.
        int offset=0;
        if(haveCycle_){
            auto score=[this](int shift){float sum=0;for(int i=0;i<N;i+=4)sum+=sourceCycle_[i]*capture_[(i+shift)&(N-1)];return sum;};
            float best=score(0);
            for(int j=-32;j<=32;j+=4){float q=score(j);if(q>best){best=q;offset=j;}}
            const int base=offset;for(int j=base-3;j<=base+3;++j){float q=score(j);if(q>best){best=q;offset=j;}}
        }
        for(int i=0;i<N;++i){sourceCycle_[i]=capture_[(i+offset)&(N-1)];spectrum_[i]=C(sourceCycle_[i],0);}
        cycleEnergy_=sourceEnergy/N;
        fft(false);
        const float sourceHz=rate_/period;
        const int sourceMax=std::min(N/2-1,int(.46f*period));
        float peak=1e-9f;for(int k=1;k<=sourceMax;++k)peak=std::max(peak,std::abs(spectrum_[k]));
        // Log-envelope smoothing across nearby harmonics; no post-EQ or source PCM overlay.
        const int width=std::clamp(int(280.f/sourceHz),1,4);
        const float floor=std::log(peak*.001f);
        for(int k=1;k<=sourceMax;++k)logMagnitude_[k]=std::log(std::max(std::abs(spectrum_[k]),peak*.001f));
        for(int k=1;k<N/2;++k){float sum=0,weight=0;
            for(int j=std::max(1,k-width);j<=std::min(sourceMax,k+width);++j){float w=float(width+1-std::abs(j-k));sum+=w*logMagnitude_[j];weight+=w;}
            envelope_[k]=weight>0?sum/weight:floor;
        }
        envelope_[0]=envelope_[1];envelope_[N/2]=envelope_[N/2-1];
        const float mapping=targetHz/(sourceHz*formantRatio_);
        spectrum_[0]=spectrum_[N/2]=C{};
        for(int k=1;k<N/2;++k){
            const float mapped=k*mapping;
            const float taper=std::clamp((.47f*rate_-k*targetHz)/std::max(targetHz,.04f*rate_),0.f,1.f);
            const float gain=std::exp(std::clamp(env(mapped)-env(float(k)),-6.9f,6.9f));
            spectrum_[k]*=(k<=sourceMax?taper*gain:0.f);spectrum_[N-k]=std::conj(spectrum_[k]);
        }
        fft(true);
        // Collapse the in-flight interpolation before replacing the next cycle.
        float synthesizedEnergy=0;for(int i=0;i<N;++i){float x=spectrum_[i].real()/N;synthesizedEnergy+=x*x;}
        const float gainLimit=std::clamp(std::sqrt(sourceEnergy/(synthesizedEnergy+1e-12f)),.5f,2.f);
        const float fade=fadeWeight(cycleFade_);
        for(int i=0;i<N;++i){const float x=gainLimit*spectrum_[i].real()/N;previous_[i]=haveCycle_?step(previous_[i],cycle_[i],fade):x;cycle_[i]=x;}
        cycleFade_=haveCycle_?0.f:1.f;
        if(!haveCycle_)firstCycleSample_=seen_;
        haveCycle_=true;age_=unsigned(period);
    }
    static float interpolate(const std::array<float,N>& a,float p) noexcept {float x=p*N;int i=int(x);return a[i&(N-1)]+(a[(i+1)&(N-1)]-a[i&(N-1)])*(x-i);}
    float noiseSample(float x) noexcept {
        const float period=f0_>0?rate_/f0_:0;
        const bool validPeriod=period>1&&seen_>unsigned(period+3);
        const unsigned delay=unsigned(period);const float frac=period-delay;
        float y=0;
        for(int k=0;k<Bands;++k){
            auto& band=bands_[k];
            const float in=band.input.tick(x);
            band.energy=step(band.energy,in*in,envA_);
            if(k>=3){
                auto& history=bandHistory_[k-3];history[(pos_-1)&(H-1)]=in;
                const float a=history[(pos_-1-delay)&(H-1)],b=history[(pos_-2-delay)&(H-1)];
                const float delayed=validPeriod?a+(b-a)*frac:0;
                band.delayedEnergy=step(band.delayedEnergy,delayed*delayed,envA_);
                band.cross=step(band.cross,in*delayed,envA_);
            }
            noise_^=noise_<<13;noise_^=noise_>>17;noise_^=noise_<<5;
            const float n=float(noise_>>8)*(2.f/16777216.f)-1.f;
            const float excitation=band.output.tick(n);
            band.noiseEnergy=step(band.noiseEnergy,excitation*excitation,envA_);
            if((pos_&15u)==0){
                const float corr=validPeriod&&k>=3?std::clamp(band.cross/std::sqrt(band.energy*band.delayedEnergy+1e-12f),0.f,1.f):0;
                const float coherent=std::max(std::clamp((corr-.12f)/.88f,0.f,1.f),k<3?1.f:k==3?.75f:0.f);
                const float residual=1-voiced_*coherent;
                // Avoid boosting tiny upper-band residuals of nearly periodic tones.
                // Substantial fricative energy keeps its independent excitation.
                const float salience=k<3?residual:std::clamp(band.energy/(.002f*energy_+1e-12f),.05f,1.f);
                const float target=band.energy*residual*salience;
                band.gain=std::min(4.f,std::sqrt(target/(band.noiseEnergy+1e-7f)));
            }
            y+=excitation*band.gain;
        }
        return y*.8f;
    }

public:
    bool prepare(double rate) noexcept {
        if(!std::isfinite(rate)||rate<44100||rate>96000)return false;
        *this=Core{};rate_=float(rate);invRate_=1/rate_;dec_=std::max(1,int(std::lround(rate/8000.)));dr_=rate_/dec_;
        minLag_=std::max(2,int(dr_/900.f)-1);
        auto a=[rate](double seconds){return float(-std::expm1(-1/(rate*seconds)));};
        alpha_=a(.003);voiceAttack_=a(.0018);voiceRelease_=a(.009);envA_=a(.002);cycleStep_=1/(rate_*.0015f);
        evidenceA_=float(-std::expm1(-1/(dr_*.004f)));
        loA_=float(-std::expm1(-2*pi*700/rate));
        constexpr std::array<float,Bands> centers{250,550,1300,3000,6500,11500};
        for(int i=0;i<Bands;++i){bands_[i].input.prepare(rate_,centers[i],i==0?0:i==Bands-1?2:1);bands_[i].output=bands_[i].input;}
        for(int i=0;i<N;++i)roots_[i]=C(std::cos(-2*pi*i/N),std::sin(-2*pi*i/N));
        ready_=true;return setParameters(params_);
    }
    bool setParameters(const Parameters& p) noexcept {
        if(!ready_||!p.valid())return false;
        params_=p;pitchTarget_=std::exp2(p.pitch/12);formantTarget_=std::exp2(p.formant/12);flatHz_=440*std::exp2((p.flattenNote-69)/12.f);
        if(seen_==0){pitchRatio_=pitchTarget_;formantRatio_=formantTarget_;mix_=p.mix;transform_=(p.pitch!=0||p.formant!=0||p.flatten)?1:0;}
        return true;
    }
    int latencySamples() const noexcept {return 0;} // no imposed transport offset; not a perceptual latency claim
    unsigned firstLockSamples() const noexcept {return lockSample_;}
    unsigned capturedPeriodSamples() const noexcept {return age_;}
    // Acquisition telemetry measured from prepare, not host latency compensation.
    unsigned firstCycleSamples() const noexcept {return firstCycleSample_;}
    unsigned firstSettledVoicingSamples() const noexcept {return firstSettledSample_;}
    float wetAmount() const noexcept {return mix_*transform_;}
    float detectedHz() const noexcept {return confidence_>.78f?f0_:0;}
    std::size_t storageBytes() const noexcept {return sizeof(*this);}
    bool process(float* data,int count) noexcept {
        if(!ready_||!data||count<0)return false;
        for(int i=0;i<count;++i){const float x=finite(data[i]);history_[pos_++&(H-1)]=x;if(seen_<0x7fffffffu)++seen_;
            detect(x);
            if(observationHz_>0&&confidence_>.78f){
                const float horizon=std::min(float(pos_-observationSample_),rate_*.012f);
                f0_=std::clamp(observationHz_+slope_*horizon,65.f,900.f);
            }
            const float noise=noiseSample(x);energy_=step(energy_,x*x,envA_);
            pitchRatio_=parameterStep(pitchRatio_,pitchTarget_,alpha_);formantRatio_=parameterStep(formantRatio_,formantTarget_,alpha_);mix_=parameterStep(mix_,params_.mix,alpha_);
            transform_=parameterStep(transform_,(params_.pitch!=0||params_.formant!=0||params_.flatten)?1.f:0.f,alpha_);
            const float targetHz=std::clamp((params_.flatten?flatHz_:f0_)*pitchRatio_,25.f,1800.f);
            if(f0_>0){sourcePhase_+=f0_*invRate_;if(sourcePhase_>=1||refreshCycle_){sourcePhase_=sourcePhase_>=1?sourcePhase_-1:0; if(confidence_>.78f)rebuild(rate_/std::max(65.f,f0_-slope_*rate_/(2*f0_)),targetHz);refreshCycle_=false;}}
            const float v=modelVoicingTarget();voiced_=step(voiced_,v,v>voiced_?voiceAttack_:voiceRelease_);
            if(firstSettledSample_==0&&voiced_>=.9f)firstSettledSample_=seen_;
            phase_+=targetHz*invRate_;if(phase_>=1)phase_-=1;cycleFade_=std::min(1.f,cycleFade_+cycleStep_);
            const float level=std::min(1.f,std::sqrt(energy_/(cycleEnergy_+1e-12f)));
            const float f=fadeWeight(cycleFade_);
            const float periodic=level*step(interpolate(previous_,phase_),interpolate(cycle_,phase_),f);
            // Full wet is one synthesized stream. Dry is only the explicit mix/neutral transition.
            const float wet=finite(voiced_*periodic+noise);
            const float amount=mix_*transform_;
            data[i]=amount==1.f?wet:amount==0.f?x:finite(x+amount*(wet-x));
        }return true;
    }
};
} // namespace arsonmix::bender
