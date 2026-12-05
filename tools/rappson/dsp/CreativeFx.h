// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>
namespace rappson::dsp {
inline constexpr float pi=3.14159265358979323846f;
inline float coefficient(double rate,double ms) noexcept {return static_cast<float>(1.-std::exp(-1000./(rate*ms)));}
inline float finiteSample(float x) noexcept {return std::isfinite(x)?std::clamp(x,-8.f,8.f):0.f;}
inline float flush(float x) noexcept {return std::abs(x)<1.e-20f?0.f:x;}
inline float blend(float a,float b,float x) noexcept {return a+x*(b-a);}
struct Stereo {float l=0,r=0;};
inline Stereo blend(Stereo a,Stereo b,float x) noexcept{return {blend(a.l,b.l,x),blend(a.r,b.r,x)};}
struct Smooth {
    float value=0,target=0,alpha=1;
    void init(float v,float a) noexcept {value=target=v;alpha=a;}
    float tick() noexcept {value=flush(value+alpha*(target-value));return value;}
};
class CreativeFx final {
public:
    void prepare(double rate){
        rate_=rate;delay_.assign(static_cast<std::size_t>(std::ceil(rate*1.02))+4,{});
        a_=coefficient(rate,8);release_=coefficient(rate,100);
        breathA_=coefficient(rate,.12);
        echoLowA_=1.f-std::exp(-2.f*pi*5200.f/static_cast<float>(rate));
        echoDcA_=1.f-std::exp(-2.f*pi*110.f/static_cast<float>(rate));
        delayFadeStep_=1.f/static_cast<float>(std::max(1.,std::round(rate*.025)));reset();
    }
    std::size_t heapBytes()const noexcept{return delay_.capacity()*sizeof(Stereo);}
    void reset() noexcept {
        std::fill(delay_.begin(),delay_.end(),Stereo{});cursor_=0;phase_=0;
        low_={};tubeLow_={};previousDrive_={};envelope_=0;
        delaySamples_=nextDelay_=static_cast<float>(rate_*.25);feedback_=0;
        echoLow_={};echoDc_={};delayFade_=1.f;delayReady_=false;
    }
    void configure(float breathTone,float tubeTone,float attackMs) noexcept {
        breathA_=1.f-std::exp(-2.f*pi*(1800.f+breathTone*22.f)/static_cast<float>(rate_));
        tubeA_=1.f-std::exp(-2.f*pi*(1200.f+tubeTone*95.f)/static_cast<float>(rate_));
        attack_=coefficient(rate_,attackMs);
    }
    Stereo breath(Stereo x,float amount) noexcept {
        low_.l=flush(low_.l+breathA_*(x.l-low_.l));low_.r=flush(low_.r+breathA_*(x.r-low_.r));
        return {x.l+amount*.65f*(x.l-low_.l),x.r+amount*.65f*(x.r-low_.r)};
    }
    // First-order antiderivative antialiasing of a bounded cubic soft clip.
    // The sample average is an intentional half-sample coloration of this FX,
    // not a change in the engine's integer dry-alignment contract.
    static float shape(float x) noexcept {x=std::clamp(x,-1.f,1.f);return x*(1.5f-.5f*x*x);}
    static float integral(float x) noexcept {const float a=std::abs(x);return a>=1.f?a-.375f:a*a*(.75f-.125f*a*a);}
    static float soft(float x,float previous) noexcept {
        const float d=x-previous;
        return std::abs(d)<1.e-3f?shape(.5f*(x+previous)):(integral(x)-integral(previous))/d;
    }
    Stereo tube(Stereo x,float amount,float mix) noexcept {
        const float drive=1.f+5.f*amount;
        const Stereo z{x.l*drive,x.r*drive};
        const float gain=1.f/(1.f+2.f*amount);
        const Stereo y{soft(z.l,previousDrive_.l)*gain,soft(z.r,previousDrive_.r)*gain};
        previousDrive_=z;
        tubeLow_.l=flush(tubeLow_.l+tubeA_*(y.l-tubeLow_.l));tubeLow_.r=flush(tubeLow_.r+tubeA_*(y.r-tubeLow_.r));
        return blend(x,tubeLow_,mix*amount);
    }
    Stereo compress(Stereo x,float amount,float mix) noexcept {
        const float peak=std::max(std::abs(x.l),std::abs(x.r));
        envelope_=flush(envelope_+(peak>envelope_?attack_:release_)*(peak-envelope_));
        const float threshold=1.f-.90f*amount;
        const float over=std::max(0.f,envelope_-threshold);
        const float reduction=1.f/(1.f+over*(1.f+10.f*amount));
        return blend(x,{x.l*reduction,x.r*reduction},mix*amount);
    }
    Stereo echo(Stereo x,float ms,float feedback,float mix) noexcept {
        if(delay_.empty())return x;
        const float target=std::clamp(ms*static_cast<float>(rate_*.001),1.f,static_cast<float>(delay_.size()-2));
        if(!delayReady_){delaySamples_=nextDelay_=target;delayReady_=true;}
        if(delayFade_>=1.f&&std::abs(target-delaySamples_)>1.f){nextDelay_=target;delayFade_=0.f;}
        const auto tap=[&](float delay){
            const auto whole=static_cast<std::size_t>(delay);
            const auto i=cursor_>=whole?cursor_-whole:cursor_+delay_.size()-whole;
            const auto j=i?i-1:delay_.size()-1;
            return blend(delay_[i],delay_[j],delay-static_cast<float>(whole));
        };
        auto wet=tap(delaySamples_);
        if(delayFade_<1.f){
            const float u=delayFade_;wet=blend(wet,tap(nextDelay_),u*u*(3.f-2.f*u));
            delayFade_=std::min(1.f,delayFade_+delayFadeStep_);
            if(delayFade_>=1.f)delaySamples_=nextDelay_;
        }
        feedback_+=a_*(std::clamp(feedback,0.f,.95f)-feedback_);
        // Roll off lows/highs on repeats; dry stereo is never narrowed or delayed.
        echoLow_.l=flush(echoLow_.l+echoLowA_*(wet.l-echoLow_.l));
        echoLow_.r=flush(echoLow_.r+echoLowA_*(wet.r-echoLow_.r));
        echoDc_.l=flush(echoDc_.l+echoDcA_*(echoLow_.l-echoDc_.l));
        echoDc_.r=flush(echoDc_.r+echoDcA_*(echoLow_.r-echoDc_.r));
        const Stereo repeat{echoLow_.l-echoDc_.l,echoLow_.r-echoDc_.r};
        const float send=std::min(1.f,mix*20.f);
        // Left injection, right-to-left and left-to-right cross feedback.
        // Convex tap crossfade and <=.95 feedback keep the loop bounded.
        const float mid=.5f*(x.l+x.r);
        delay_[cursor_]={flush(mid*send+repeat.r*feedback_),flush(repeat.l*feedback_)};
        if(++cursor_==delay_.size())cursor_=0;
        return {x.l+mix*repeat.l,x.r+mix*repeat.r};
    }
    Stereo mutate(Stereo x,float hz,float depth,float mix) noexcept {
        // Bounded oscillator, no table allocation; bipolar ring modulation.
        phase_+=hz/static_cast<float>(rate_);if(phase_>=1.f)phase_-=1.f;
        if(mix<1.e-6f||depth<1.e-6f)return x;
        const float v=std::sin(2.f*pi*phase_);
        const float g=blend(1.f,v,depth*mix);
        return {x.l*g,x.r*g};
    }
private:
    double rate_=48000;
    std::vector<Stereo> delay_;
    std::size_t cursor_=0;
    float a_=0,attack_=0,release_=0,breathA_=0,tubeA_=0,envelope_=0,delaySamples_=0,feedback_=0,phase_=0;
    float echoLowA_=0,echoDcA_=0,nextDelay_=0,delayFade_=1,delayFadeStep_=1;
    bool delayReady_=false;
    Stereo low_{},tubeLow_{},previousDrive_{},echoLow_{},echoDc_{};
};
}
