// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DspPrimitives.h"
#include <array>
namespace rappson::dsp {
// Causal, fixed-storage spectral-envelope shaping. LPC estimates the dry
// vocal envelope; a bounded parallel band bank applies the warped/original
// envelope ratio to the pitch-synchronous output. Not exact LPC resynthesis.
template<bool LazyNeutral=false> class FormantEnvelopeCore final {
public:
    static constexpr unsigned bands=9,order=12,window=240;
    void prepare(double rate) noexcept {
        rate_=rate;dec_=std::max(1,static_cast<int>(std::lround(rate/12000.)));
        fs_=rate/dec_;lowA_=static_cast<float>(1.-std::exp(-2.*pi*4000./rate));
        smoothing_=coefficient(rate,12);control_=std::max(1u,static_cast<unsigned>(rate*.010));
        for(unsigned i=0;i<bands;++i){
            const float w=2.f*pi*centers_[i]/static_cast<float>(rate);
            const float a=std::sin(w)/(2.f*1.4f),den=1.f+a;
            filters_[i].b=a/den;filters_[i].a1=-2.f*std::cos(w)/den;filters_[i].a2=(1.f-a)/den;
        }
        for(unsigned i=0;i<window;++i)
            hann_[i]=.5-.5*std::cos(2.*pi*i/(window-1));
        for(unsigned i=0;i<bands;++i)
            originalBasis_[i]=basis(centers_[i]);
        reset();
    }
    void reset() noexcept {
        ring_={};cursor_=filled_=counter_=decCounter_=0;low1_=low2_=previous_=0;
        gain_={};target_={};for(auto& f:filters_)f.z1=f.z2=0;
        ready_=false;amount_=0;cachedRatio_=0;filterActive_=false;requested_=false;
    }
    // Source is the latency-aligned dry mid. No extra delay is introduced.
    void analyse(float dry,bool voiced,float ratio) noexcept {
        low1_=flush(low1_+lowA_*(dry-low1_));low2_=flush(low2_+lowA_*(low1_-low2_));
        if(++decCounter_>=dec_){
            decCounter_=0;ring_[cursor_]=low2_-.92f*previous_;previous_=low2_;
            cursor_=(cursor_+1)%window;filled_=std::min(window,filled_+1);
        }
        if constexpr(LazyNeutral){
            requested_=voiced&&std::abs(ratio-1.f)>=.002f;
            if(requested_)filterActive_=true;
            if(!requested_&&!filterActive_)return;
        }
        if(!voiced||std::abs(ratio-1.f)<.002f){target_={};ready_=false;return;}
        if(++counter_<control_)return;
        counter_=0;target_={};ready_=false;
        if(filled_<window)return;
        std::array<double,window> frame{};
        double mean=0;
        for(unsigned i=0;i<window;++i)mean+=ring_[i];
        mean/=window;
        for(unsigned i=0;i<window;++i)
            frame[i]=(ring_[(cursor_+i)%window]-mean)*hann_[i];
        std::array<double,order+1> ac{},a{};
        for(unsigned lag=0;lag<=order;++lag)
            for(unsigned j=lag;j<window;++j)ac[lag]+=frame[j]*frame[j-lag];
        if(ac[0]<1.e-8)return;
        a[0]=1.;double error=ac[0]*1.001;
        for(unsigned k=1;k<=order;++k){
            double residual=ac[k];for(unsigned j=1;j<k;++j)residual+=a[j]*ac[k-j];
            const double reflection=std::clamp(-residual/std::max(error,1.e-12),-.96,.96);
            auto next=a;next[k]=reflection;
            for(unsigned j=1;j<k;++j)next[j]=a[j]+reflection*a[k-j];
            a=next;error*=1.-reflection*reflection;
        }
        ratio=std::clamp(ratio,.5f,2.f);
        // Cache only frequency-dependent terms, never the changing LPC coefficients.
        // Exact ratio comparison avoids quantization and preserves the M5b transfer.
        if(ratio!=cachedRatio_){
            for(unsigned i=0;i<bands;++i){
                const double warped=static_cast<double>(centers_[i])/ratio;
                if(warped>=100.&&warped<=fs_*.43)warpedBasis_[i]=basis(warped);
            }
            cachedRatio_=ratio;
        }
        for(unsigned i=0;i<bands;++i){
            const double warped=static_cast<double>(centers_[i])/ratio;
            if(warped<100.||warped>fs_*.43)continue;
            const double original=denominator(a,originalBasis_[i]),desired=denominator(a,warpedBasis_[i]);
            // Compensate the envelope, not the excitation. Bounded gain
            // and partial band overlap avoid unstable all-pole filtering.
            target_[i]=static_cast<float>(std::clamp(std::sqrt(original/desired)-1.,-.65,.85));
        }
        ready_=true;
    }
    float process(float x,bool voiced) noexcept {
        amount_+=smoothing_*((voiced?1.f:0.f)-amount_);
        if constexpr(LazyNeutral)if(!filterActive_)return finiteSample(x);
        float delta=0;
        for(unsigned i=0;i<bands;++i){
            gain_[i]=flush(gain_[i]+smoothing_*(target_[i]-gain_[i]));
            delta+=gain_[i]*filters_[i].tick(x);
        }
        if constexpr(LazyNeutral){
            if(!requested_&&!ready_&&std::all_of(gain_.begin(),gain_.end(),[](float x){return x==0.f;})){
                filterActive_=false;for(auto& f:filters_)f.z1=f.z2=0;
            }
        }
        return finiteSample(x+amount_*.65f*delta);
    }
    bool ready()const noexcept{return ready_;}
private:
    struct Basis {std::array<double,order> c{},s{};};
    Basis basis(double hz)const noexcept {
        Basis b;const double w=2.*pi*hz/fs_;
        for(unsigned k=1;k<=order;++k){b.c[k-1]=std::cos(w*k);b.s[k-1]=std::sin(w*k);}
        return b;
    }
    static double denominator(const std::array<double,order+1>& a,const Basis& b) noexcept {
        double r=1.,im=0.;
        for(unsigned k=1;k<=order;++k){r+=a[k]*b.c[k-1];im-=a[k]*b.s[k-1];}
        return std::max(1.e-5,r*r+im*im);
    }
    struct Band {
        float b=0,a1=0,a2=0,z1=0,z2=0;
        float tick(float x)noexcept{
            const float y=b*x+z1;
            z1=flush(z2-a1*y);z2=flush(-b*x-a2*y);return y;
        }
    };
    static constexpr std::array<float,bands> centers_{250,350,500,700,1000,1400,2000,2800,3900};
    double rate_=48000,fs_=12000;int dec_=4,decCounter_=0;
    unsigned cursor_=0,filled_=0,counter_=0,control_=480;
    float low1_=0,low2_=0,previous_=0,lowA_=0,smoothing_=0,amount_=0;
    bool ready_=false,filterActive_=false,requested_=false;
    std::array<float,window> ring_{};
    std::array<double,window> hann_{};
    std::array<Basis,bands> originalBasis_{},warpedBasis_{};
    float cachedRatio_=0;
    std::array<float,bands> gain_{},target_{};
    std::array<Band,bands> filters_{};
};
using FormantEnvelope=FormantEnvelopeCore<false>;
using LazyFormantEnvelope=FormantEnvelopeCore<true>;
// Slow pitch contour + faster modulation contour. This preserves some
// vibrato with Humanize, rather than merely disabling sustained tuning.
// Reset on genuine note changes; zero Humanize is still hard tune.
class VocalContour final {
public:
    void prepare(double controlRate)noexcept{
        fastA_=coefficient(controlRate,12);slowA_=coefficient(controlRate,85);reset();
    }
    void reset()noexcept{fast_=slow_=0;initialized_=false;}
    float update(float midi,bool newNote,float humanize,float sustain)noexcept{
        if(newNote||!initialized_){fast_=slow_=midi;initialized_=true;}
        fast_+=fastA_*(midi-fast_);slow_+=slowA_*(midi-slow_);
        return humanize*sustain*std::clamp(fast_-slow_,-.5f,.5f);
    }
private:
    float fast_=0,slow_=0,fastA_=0,slowA_=0;bool initialized_=false;
};
class TransientGuard final {
public:
    void prepare(double rate)noexcept{
        fastA_=coefficient(rate,.8);slowA_=coefficient(rate,12);
        release_=coefficient(rate,3);attackStep_=1.f/static_cast<float>(std::max(1.,std::round(rate*.001)));holdSamples_=std::max(1u,static_cast<unsigned>(rate*.003));reset();
    }
    void reset()noexcept{fast_=slow_=previous_=0;gain_=1;hold_=0;}
    float process(float x,bool stablePeriodic=false)noexcept{
        const float e=x*x;fast_=flush(fast_+fastA_*(e-fast_));slow_=flush(slow_+slowA_*(e-slow_));
        const float delta=std::abs(x-previous_);previous_=x;
        if(!stablePeriodic&&fast_>4.f*slow_+1.e-6f&&delta>.015f)hold_=holdSamples_;
        if(hold_){--hold_;gain_=std::max(0.f,gain_-attackStep_);}
        else gain_+=release_*(1.f-gain_);
        return gain_;
    }
private:
    float fast_=0,slow_=0,previous_=0,gain_=1,fastA_=0,slowA_=0,release_=0,attackStep_=1;
    unsigned hold_=0,holdSamples_=1;
};
}
