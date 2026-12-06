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
    float alpha_=0,voiceAttack_=0,voiceRelease_=0,cycleStep_=0,loA_=0,hiA_=0,envA_=0;
    float decSum_=0,decLP_=0,inLo_=0,inHi_=0,outLo_=0,outHi_=0;
    std::array<float,3> bandEnergy_{},noiseEnergy_{},noiseGain_{};
    unsigned pos_=0,seen_=0,dp_=0,ds_=0,noise_=0x92d68ca2u,lockSample_=0,age_=0;
    int dec_=1,dc_=0,minLag_=0,maxLag_=0,lag_=0,window_=0,wait_=0;
    bool ready_=false,haveCycle_=false;
    static float step(float v,float t,float a) noexcept {return v+(t-v)*a;}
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
    void detect(float x) noexcept {
        decLP_=step(decLP_,x,loA_);decSum_+=decLP_;
        if(++dc_!=dec_)return;
        detector_[dp_++&(D-1)]=decSum_/float(dec_);dc_=0;decSum_=0;ds_=std::min(ds_+1,unsigned(D));
        if(wait_>0){--wait_;return;}
        if(lag_==0){
            // Freeze one causal snapshot. Short high-note acquisition, then longer low-note search.
            const int available=int(ds_);window_=std::min(84,available/2);
            maxLag_=std::min(int(std::ceil(dr_/65.f))+1,available-window_-1);
            if(window_<16||maxLag_<minLag_+3)return;
            for(int i=0;i<window_+maxLag_;++i)frame_[i]=detector_[(dp_-unsigned(window_+maxLag_)+unsigned(i))&(D-1)];
            lag_=minLag_;
        }
        const int end=window_+maxLag_;
        // Six lag correlations per decimated tick, bounded independent of callback size.
        for(int work=0;work<6&&lag_<=maxLag_;++work,++lag_){
            float ab=0,aa=0,bb=0;
            for(int i=maxLag_;i<end;i+=2){const float a=frame_[i],b=frame_[i-lag_];ab+=a*b;aa+=a*a;bb+=b*b;}
            scores_[lag_]=aa>1e-7f&&bb>1e-7f?ab/std::sqrt(aa*bb):0.f;
        }
        if(lag_<=maxLag_)return;
        const auto best=*std::max_element(scores_.begin()+minLag_,scores_.begin()+maxLag_+1);
        float candidate=0,q=0;
        for(int i=minLag_+1;i<maxLag_;++i){const float a=scores_[i-1],b=scores_[i],c=scores_[i+1];
            if(b<.78f||b<a||b<=c||b<best*.91f)continue;
            const float off=std::clamp(.5f*(a-c)/(a-2*b+c),-.5f,.5f);
            const float hz=dr_/(i+off);if(hz>=65&&hz<=900){candidate=hz;q=b;break;}
        }
        if(candidate>0){
            if(f0_==0||std::abs(candidate-f0_)>.15f*f0_)f0_=candidate;else f0_=step(f0_,candidate,.65f);
            confidence_=q;if(lockSample_==0)lockSample_=seen_;
        }else confidence_=0;
        lag_=0;wait_=std::max(1,int(dr_*.0015f));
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
        const int sourceMax=std::min(N/2-1,int(.46f*rate_/f0_));
        float peak=1e-9f;for(int k=1;k<=sourceMax;++k)peak=std::max(peak,std::abs(spectrum_[k]));
        // Log-envelope smoothing across nearby harmonics; no post-EQ or source PCM overlay.
        const int width=std::clamp(int(280.f/f0_),1,4);
        const float floor=std::log(peak*.001f);
        for(int k=1;k<=sourceMax;++k)logMagnitude_[k]=std::log(std::max(std::abs(spectrum_[k]),peak*.001f));
        for(int k=1;k<N/2;++k){float sum=0,weight=0;
            for(int j=std::max(1,k-width);j<=std::min(sourceMax,k+width);++j){float w=float(width+1-std::abs(j-k));sum+=w*logMagnitude_[j];weight+=w;}
            envelope_[k]=weight>0?sum/weight:floor;
        }
        envelope_[0]=envelope_[1];envelope_[N/2]=envelope_[N/2-1];
        const float mapping=targetHz/(f0_*formantRatio_);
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
        const float gainLimit=std::min(1.f,2.f*std::sqrt(sourceEnergy/(synthesizedEnergy+1e-12f)));
        for(int i=0;i<N;++i){const float x=gainLimit*spectrum_[i].real()/N;previous_[i]=haveCycle_?step(previous_[i],cycle_[i],cycleFade_):x;cycle_[i]=x;}
        cycleFade_=haveCycle_?0.f:1.f;haveCycle_=true;age_=unsigned(period);
    }
    static float interpolate(const std::array<float,N>& a,float p) noexcept {float x=p*N;int i=int(x);return a[i&(N-1)]+(a[(i+1)&(N-1)]-a[i&(N-1)])*(x-i);}
    float noiseSample(float x) noexcept {
        inLo_=step(inLo_,x,loA_);inHi_=step(inHi_,x,hiA_);
        const std::array<float,3> in{inLo_,inHi_-inLo_,x-inHi_};
        noise_^=noise_<<13;noise_^=noise_>>17;noise_^=noise_<<5;
        const float n=float(noise_>>8)*(2.f/16777216.f)-1.f;
        outLo_=step(outLo_,n,loA_);outHi_=step(outHi_,n,hiA_);
        const std::array<float,3> out{outLo_,outHi_-outLo_,n-outHi_};float y=0;
        // Envelope-derived stochastic excitation, never a parallel copy of the source waveform.
        for(int k=0;k<3;++k){bandEnergy_[k]=step(bandEnergy_[k],in[k]*in[k],envA_);noiseEnergy_[k]=step(noiseEnergy_[k],out[k]*out[k],envA_);}
        if((pos_&15u)==0)for(int k=0;k<3;++k)noiseGain_[k]=std::min(4.f,std::sqrt(bandEnergy_[k]/(noiseEnergy_[k]+1e-7f)));
        for(int k=0;k<3;++k)y+=out[k]*noiseGain_[k];
        return y;
    }
public:
    bool prepare(double rate) noexcept {
        if(!std::isfinite(rate)||rate<44100||rate>96000)return false;
        *this=Core{};rate_=float(rate);invRate_=1/rate_;dec_=std::max(1,int(std::lround(rate/8000.)));dr_=rate_/dec_;
        minLag_=std::max(2,int(dr_/900.f)-1);
        auto a=[rate](double seconds){return float(-std::expm1(-1/(rate*seconds)));};
        alpha_=a(.003);voiceAttack_=a(.004);voiceRelease_=a(.007);envA_=a(.002);cycleStep_=1/(rate_*.003f);
        loA_=float(-std::expm1(-2*pi*700/rate));hiA_=float(-std::expm1(-2*pi*3000/rate));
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
    float detectedHz() const noexcept {return confidence_>.78f?f0_:0;}
    std::size_t storageBytes() const noexcept {return sizeof(*this);}
    bool process(float* data,int count) noexcept {
        if(!ready_||!data||count<0)return false;
        for(int i=0;i<count;++i){const float x=finite(data[i]);history_[pos_++&(H-1)]=x;if(seen_<0x7fffffffu)++seen_;
            detect(x);const float noise=noiseSample(x);energy_=step(energy_,x*x,envA_);
            pitchRatio_=parameterStep(pitchRatio_,pitchTarget_,alpha_);formantRatio_=parameterStep(formantRatio_,formantTarget_,alpha_);mix_=parameterStep(mix_,params_.mix,alpha_);
            transform_=parameterStep(transform_,(params_.pitch!=0||params_.formant!=0||params_.flatten)?1.f:0.f,alpha_);
            const float targetHz=std::clamp((params_.flatten?flatHz_:f0_)*pitchRatio_,25.f,1800.f);
            if(f0_>0){sourcePhase_+=f0_*invRate_;if(sourcePhase_>=1){sourcePhase_-=1; if(confidence_>.78f)rebuild(rate_/f0_,targetHz);}}
            const float v=haveCycle_&&confidence_>.78f&&energy_>1e-8f?1.f:0.f;voiced_=step(voiced_,v,v>voiced_?voiceAttack_:voiceRelease_);
            phase_+=targetHz*invRate_;if(phase_>=1)phase_-=1;cycleFade_=std::min(1.f,cycleFade_+cycleStep_);
            const float level=std::min(1.f,std::sqrt(energy_/(cycleEnergy_+1e-12f)));
            const float periodic=level*step(interpolate(previous_,phase_),interpolate(cycle_,phase_),cycleFade_);
            // Full wet is one synthesized stream. Dry is only the explicit mix/neutral transition.
            const float wet=finite(voiced_*periodic+(1-voiced_)*noise);
            const float amount=mix_*transform_;
            data[i]=amount==1.f?wet:amount==0.f?x:finite(x+amount*(wet-x));
        }return true;
    }
};
} // namespace arsonmix::bender
