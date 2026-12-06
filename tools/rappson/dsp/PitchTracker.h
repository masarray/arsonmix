// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rappson::dsp {
// Decimated YIN difference + cumulative mean normalized difference.
// Immutable analysis frame, bounded work spread across the following hop.
// No zero padding, no allocations, no callback-sized analysis spikes.
class PitchTracker final {
public:
    struct Observation {double at=0.;float hz=0.f,confidence=0.f;};
    enum class Analysis { balanced, live, fastHigh };
    void prepare(double rate,Analysis profile=Analysis::balanced,bool advanced=false,bool fractionalGuard=false,bool harmonicEvidence=false,bool centredEvidence=false,bool spectralEvidence=false) noexcept {
        advanced_=advanced;fractionalGuard_=fractionalGuard;harmonicEvidence_=harmonicEvidence;centredEvidence_=centredEvidence&&advanced&&profile!=Analysis::fastHigh;
        spectralEvidence_=spectralEvidence&&centredEvidence_;
        rate_=rate;dec_=std::max(1,static_cast<int>(std::lround(rate/8000.)));
        fs_=rate/dec_;
        // The default profile is the qualified v0.4.1 algorithm unchanged.
        // Shorter source windows and analysis hops reduce observation age.
        profile_=profile;window_=profile==Analysis::fastHigh?64:profile==Analysis::live?96:128;
        const double seconds=profile==Analysis::fastHigh?.003:profile==Analysis::live?.004:.006;
        hop_=std::max(16,static_cast<int>(std::lround(fs_*seconds)));
        if(profile==Analysis::balanced)hop_=std::max(24,hop_);
        alpha_=static_cast<float>(1.-std::exp(-2.*3.141592653589793*2400./rate));
        reset();
    }
    void reset() noexcept {
        ring_={};frame_={};difference_={};observations_={};
        guard_={};guardCount_=0;previousHz_=0;low1_=low2_=0;cursor_=filled_=decCount_=hopCount_=lag_=0;
        maxLag_=minLag_=0;count_=next_=0;running_=false;center_=0.;revision_=0;
    }
    void push(float x,std::uint64_t time,unsigned inputType) noexcept {
        low1_+=alpha_*(x-low1_);low2_+=alpha_*(low1_-low2_);
        if(++decCount_<dec_)return;
        decCount_=0;
        ring_[cursor_]=low2_;cursor_=(cursor_+1)&511;filled_=std::min(512,filled_+1);
        if(running_){
            // Each hop has at most ceil(maxLag/hop) difference evaluations per tick.
            const int work=(maxLag_+hop_-1)/hop_;
            for(int n=0;n<work&&lag_<=maxLag_;++n,++lag_){
                float d=0;
                // Keep every lag pair centred on the published frame time.
                // Same tap count, same immutable history, no new lookahead.
                const int start=centredEvidence_?(maxLag_-lag_)/2:0;
                for(int j=start;j<start+window_;++j){const float v=frame_[j]-frame_[j+lag_];d+=v*v;}
                difference_[lag_]=d;
            }
            if(lag_>maxLag_){finish();running_=false;}
        }
        if(++hopCount_<hop_)return;
        hopCount_=0;
        constexpr std::array<float,5> low{145,90,65,65,55};
        constexpr std::array<float,5> high{1200,900,500,1400,400};
        const auto type=std::min(inputType,4u);
        minLag_=std::max(2,static_cast<int>(fs_/high[type]));
        const float floor=profile_==Analysis::fastHigh?std::max(160.f,low[type]):low[type];
        maxLag_=std::min(180,static_cast<int>(std::ceil(fs_/floor)));
        const int length=window_+maxLag_;
        if(filled_<length)return;
        if(advanced_&&profile_==Analysis::fastHigh){
            guardCount_=std::min(filled_,244);
            for(int j=0;j<guardCount_;++j)guard_[j]=ring_[(cursor_+512-guardCount_+j)&511];
        }
        float energy=0,mean=0;
        for(int j=0;j<length;++j){frame_[j]=ring_[(cursor_+512-length+j)&511];mean+=frame_[j];}
        mean/=static_cast<float>(length);
        for(int j=0;j<length;++j){frame_[j]-=mean;energy+=frame_[j]*frame_[j];}
        center_=static_cast<double>(time)-.5*(length-1)*dec_;
        if(energy/static_cast<float>(length)<2.e-8f){publish({center_,0,0});return;}
        lag_=1;running_=true;
    }
    Observation at(double sourceTime) const noexcept {
        return lookup(sourceTime,false);
    }
    Observation atWithRenderPeriod(double sourceTime,float& renderHz) const noexcept {
        Observation discrete{};
        const auto continuous=lookup(sourceTime,advanced_&&profile_==Analysis::balanced,&discrete);
        renderHz=continuous.hz;
        return discrete;
    }
    // The grain centre may be ahead of the output cursor but still inside
    // already published analysis history. Require a real bracket; never
    // extrapolate beyond the newest voiced observation.
    float renderHzAtCentre(double sourceTime,float currentHz) const noexcept {
        if(!advanced_||profile_!=Analysis::balanced||currentHz<=0.f)return 0.f;
        const auto o=lookup(sourceTime,true);
        if(o.at!=sourceTime||o.confidence<.84f||o.hz<=0.f)return 0.f;
        constexpr float local=1.0293022366f;
        return o.hz>=currentHz/local&&o.hz<=currentHz*local?o.hz:0.f;
    }
    // Diagnostic reference: exactly the v0.5.2 nearest-frame selector.
    Observation nearestAtForOfflineTests(double sourceTime) const noexcept {
        return lookup(sourceTime,false);
    }
    // No interpolation across voicing boundaries, stale frames or abrupt
    // note changes. Both observations must already have been published.
    static Observation interpolateVoiced(Observation nearest,Observation left,
                                         Observation right,double at,double maxSpan) noexcept {
        if(!(left.at<at&&at<right.at)||right.at-left.at>maxSpan||
           left.hz<=0.f||right.hz<=0.f||
           left.confidence<.84f||right.confidence<.84f)return nearest;
        const float ratio=right.hz/left.hz;
        // Restrict interpolation to local continuous contour (50 cents/hop).
        // Larger excursions may be speech/note boundaries, even when voiced.
        constexpr float maxRatio=1.0293022366f;
        if(ratio<1.f/maxRatio||ratio>maxRatio)return nearest;
        const float u=static_cast<float>((at-left.at)/(right.at-left.at));
        // Log-F0 interpolation is linear in musical cents. No extrapolation.
        return {at,left.hz*std::exp2(u*std::log2(ratio)),
                    std::min(left.confidence,right.confidence)};
    }
    // Rejected production candidate retained for independent experimental characterization only.
    Observation interpolatedAtForOfflineTests(double sourceTime) const noexcept {return lookup(sourceTime,advanced_&&profile_==Analysis::balanced);}
    unsigned revision() const noexcept {return revision_;}
    Observation latest() const noexcept {return count_?observations_[(next_+15)&15]:Observation{};}
private:
    Observation lookup(double sourceTime,bool interpolate,Observation* discrete=nullptr) const noexcept {
        const double limit=fs_>0?rate_*(profile_==Analysis::fastHigh?.0045:profile_==Analysis::live?.006:.009):0.;
        Observation best{},left{},right{};
        double distance=limit,before=limit,after=limit;
        bool haveLeft=false,haveRight=false;
        for(unsigned i=0;i<count_;++i){
            const auto& v=observations_[i];const auto d=std::abs(v.at-sourceTime);
            if(d<distance){distance=d;best=v;}
            if(interpolate){
                if(v.at<sourceTime&&d<before){before=d;left=v;haveLeft=true;}
                if(v.at>sourceTime&&d<after){after=d;right=v;haveRight=true;}
            }
        }
        if(discrete)*discrete=best;
        if(!interpolate||!haveLeft||!haveRight||best.at==sourceTime||
           best.hz<=0.f||best.confidence<.84f)return best;
        // Adjacent observations only: do not bridge a missing analysis hop.
        return interpolateVoiced(best,left,right,sourceTime,static_cast<double>(hop_)*dec_+1.);
    }
    // Compare fractional periods over identical recent samples, rather
    // than favouring a longer lag just because it uses a different window.
    float periodError(float period)const noexcept {
        if(period<2.f||period+65.f>guardCount_)return 1.f;
        const int whole=static_cast<int>(period);const float frac=period-whole;
        float err=0,energy=0;
        for(int k=0;k<64;++k){
            const int i=guardCount_-1-k;
            const float a=guard_[i],b=guard_[i-whole]+frac*(guard_[i-whole-1]-guard_[i-whole]);
            const float d=a-b;err+=d*d;energy+=a*a+b*b;
        }
        return err/std::max(energy,1.e-12f);
    }
    float resolvePeriod(float period,float initial)const noexcept {
        float best=period,bestError=initial;
        // An integer multiple is admitted only with substantial evidence.
        // This is not unconditional octave folding or a future-frame HMM.
        for(int multiple=2;multiple<=3;++multiple){
            const float center=period*multiple;
            if(center>fs_/55.f+1.f)break;
            for(int step=-2;step<=2;++step){
                const float candidate=center+.5f*step;
                if(candidate+65.f>guardCount_)continue;
                const float error=periodError(candidate);
                if(error<bestError*.55f&&bestError-error>.012f){best=candidate;bestError=error;}
            }
        }
        return best;
    }
    bool advanced_=false,fractionalGuard_=false,harmonicEvidence_=false,centredEvidence_=false,spectralEvidence_=false;
    int guardCount_=0;
    float previousHz_=0;
    std::array<float,244> guard_{};
    Analysis profile_=Analysis::balanced;
    int window_=128;
    void publish(Observation o) noexcept {
        if(advanced_)previousHz_=o.hz;
        observations_[next_]=o;next_=(next_+1)&15;count_=std::min(count_+1,16u);++revision_;
    }
    // Compare fractional lags on exactly the immutable YIN frame.
    // Linear interpolation at 8kHz is adequate for evidence, not audio.
    float sameFrameError(float p)const noexcept{
        const int lag=static_cast<int>(p);
        if(lag<1||lag+1>maxLag_)return 1.f;
        const float frac=p-lag;float e=0,energy=0;
        // Fractional evidence uses the same source centre; leave room for
        // the interpolation tap even at the maximum supported lag.
        const int start=centredEvidence_?(maxLag_-lag-1)/2:0;
        for(int i=start;i<start+window_;++i){
            const float x=frame_[i],y=frame_[i+lag]+frac*(frame_[i+lag+1]-frame_[i+lag]),d=x-y;
            e+=d*d;energy+=x*x+y*y;
        }
        return e/std::max(energy,1.e-12f);
    }
    // Independent frequency-domain evidence on the same causal PCM.
    // Evaluate only near a plausible integer-multiple YIN minimum.
    // Triangular taper reduces leakage; no FFT, heap, history or new hop.
    float spectralPower(float hz)const noexcept{
        const int n=window_+maxLag_;
        const float omega=static_cast<float>(6.283185307179586*hz/fs_);
        const float c=2.f*std::cos(omega),inv=2.f/static_cast<float>(n-1);
        float z1=0,z2=0;
        for(int i=0;i<n;++i){
            const float taper=1.f-std::abs(i*inv-1.f);
            const float z=frame_[i]*taper+c*z1-z2;z2=z1;z1=z;
        }
        return std::max(0.f,z1*z1+z2*z2-c*z1*z2);
    }
    bool spectralSpacing(float period,int multiple)const noexcept{
        const float f=static_cast<float>(fs_)/period;
        // Insufficient resolution is not negative evidence. Never fold
        // an isolated sinusoid or a spectrum without a distinct off-grid line.
        if((window_+maxLag_)/period<3.5f)return false;
        const float shared=spectralPower(f*multiple);
        if(shared<1.e-8f)return false;
        for(int h:{1,multiple==2?3:2}){
            const float hz=f*h;
            if(hz+f*.5f>=fs_*.45f)continue;
            const float line=spectralPower(hz);
            if(line<shared*.004f)continue;
            const float sides=std::max(spectralPower(hz-f*.5f),spectralPower(hz+f*.5f));
            if(line>2.5f*sides)return true;
        }
        return false;
    }
    float refineLag(int k)const noexcept{
        const float a=difference_[k-1],b=difference_[k],c=difference_[k+1],den=a-2*b+c;
        return k+(den>1.e-8f?std::clamp(.5f*(a-c)/den,-.5f,.5f):0.f);
    }
    void finish() noexcept {
        float sum=0;difference_[0]=1.f;
        for(int i=1;i<=maxLag_;++i){sum+=difference_[i];difference_[i]=sum>1.e-20f?difference_[i]*i/sum:1.f;}
        int best=0;
        for(int i=minLag_;i<maxLag_;++i){
            if(difference_[i]<.16f){
                while(i<maxLag_&&difference_[i+1]<difference_[i])++i;
                best=i;break;
            }
        }
        if(!best){publish({center_,0,0});return;}
        float offset=0;
        if(best>1&&best<maxLag_){
            const float a=difference_[best-1],b=difference_[best],c=difference_[best+1],den=a-2*b+c;
            if(std::abs(den)>1.e-8f)offset=std::clamp(.5f*(a-c)/den,-.5f,.5f);
        }
        float period=best+offset;
        if(advanced_&&profile_==Analysis::fastHigh){
            // Prefer a similarly strong local candidate near the previous
            // pitch, but never override a clearly better new note.
            if(previousHz_>0){
                const float oldPeriod=static_cast<float>(fs_)/previousHz_;
                int alternative=0;float score=.16f;
                for(int i=minLag_;i<maxLag_;++i){
                    if(difference_[i]>difference_[i-1]||difference_[i]>difference_[i+1])continue;
                    if(std::abs(std::log2(i/oldPeriod))>.10f)continue;
                    if(difference_[i]<score){score=difference_[i];alternative=i;}
                }
                if(alternative&&score<=difference_[best]+.018f&&
                    std::abs(std::log2(period/oldPeriod))>.30f&&
                    std::abs(std::log2(period/oldPeriod))<.75f){
                    best=alternative;period=static_cast<float>(best);
                    const float a=difference_[best-1],b=difference_[best],c=difference_[best+1];
                    if(std::abs(a-2*b+c)>1.e-8f)period+=std::clamp(.5f*(a-c)/(a-2*b+c),-.5f,.5f);
                }
            }
            // Fast mode waits for enough causal history to rule out
            // obvious sub-range harmonic locks (startup may be dry).
            if(profile_==Analysis::fastHigh&&guardCount_<244){publish({center_,0,0});return;}
            // The search is pure; avoid it when the existing veto predicate
            // cannot accept its result. Reuse the identical initial error.
            if(difference_[best]>.035f){
                const float initial=periodError(period);
                if(initial>.04f){
                    const float guarded=resolvePeriod(period,initial);
                    if(static_cast<float>(fs_)/guarded<160.f)period=guarded;
                }
            }
        }else if(advanced_){
            // Full-range profiles already have long-lag YIN evidence.
            // Never promote a later period based on a mismatched recent
            // window: that produced octave-down errors on connected speech.
            // Select a subharmonic only when a local minimum in this SAME
            // analysis frame is dramatically better than the first dip.
            float initial=difference_[best];
            // At high F0 an integer lag may miss the fractional minimum
            // while twice the period lands close to an integer. Evaluate
            // the same fitted CMND parabola already used for period
            // refinement, only in the short-period octave-veto decision.
            // Do not alter confidence, F0 interpolation or low-register policy.
            if(fractionalGuard_&&best<=10&&best>1&&best<maxLag_&&initial>.08f){
                const float a=difference_[best-1],c=difference_[best+1],den=a-2.f*initial+c;
                if(den>1.e-8f)initial=std::max(0.f,initial+.5f*(c-a)*offset+.5f*den*offset*offset);
            }
            if(initial>.08f){
                int candidate=0;float error=std::min(.020f,.25f*initial);
                for(int multiple=2;multiple<=2;++multiple){
                    const int center=best*multiple;
                    for(int i=std::max(minLag_+1,center-2);i<=std::min(maxLag_-1,center+2);++i)
                        if(difference_[i]<error&&difference_[i]<=difference_[i-1]&&difference_[i]<=difference_[i+1]){
                            error=difference_[i];candidate=i;
                        }
                }
                if(candidate){
                    best=candidate;period=static_cast<float>(best);
                    const float a=difference_[best-1],b=difference_[best],c=difference_[best+1];
                    if(std::abs(a-2*b+c)>1.e-8f)period+=std::clamp(.5f*(a-c)/(a-2*b+c),-.5f,.5f);
                }
            }
        }
        if(harmonicEvidence_&&advanced_&&profile_!=Analysis::fastHigh&&best<maxLag_-1){
            // Harmonic ambiguity is resolved by evidence, not a fixed octave
            // fold. Short-period candidates may be a dominant second/third
            // harmonic. Re-use the already computed CMND minima and compare
            // fractional waveform mismatch only for plausible multiples.
            const float initial=sameFrameError(period);
            float selectedError=initial;int selected=best;float selectedPeriod=period;
            if(initial>.012f||(spectralEvidence_&&initial>.004f)){
                for(int multiple=2;multiple<=3;++multiple){
                    int weak=0;float weakError=selectedError,weakPeriod=0.f;
                    const int c=static_cast<int>(std::lround(period*multiple));
                    for(int k=std::max(minLag_+1,c-2);k<=std::min(maxLag_-1,c+2);++k){
                        if(difference_[k]>.16f||difference_[k]>difference_[k-1]||difference_[k]>difference_[k+1])continue;
                        const float p=refineLag(k),err=sameFrameError(p);
                        // Longer period needs a material improvement. A
                        // prior near that period may support a weaker margin.
                        const float hz=static_cast<float>(fs_)/p;
                        const bool consistent=previousHz_>0.f&&std::abs(hz-previousHz_)<.08f*hz;
                        const float margin=consistent?.010f:.025f;
                        if(err<selectedError*.65f&&selectedError-err>margin){selected=k;selectedPeriod=p;selectedError=err;}
                        else if(spectralEvidence_&&err<weakError*.95f&&initial-err>.002f&&std::abs(p/(period*multiple)-1.f)<.035f){weak=k;weakPeriod=p;weakError=err;}
                    }
                    // At most one extra candidate per integer multiple.
                    if(weak&&weakError<selectedError*.95f&&spectralSpacing(weakPeriod,multiple)){
                        selected=weak;selectedPeriod=weakPeriod;selectedError=weakError;
                    }
                }
            }
            best=selected;period=selectedPeriod;
        }
        const float hz=static_cast<float>(fs_)/period;
        if(profile_==Analysis::fastHigh&&hz<160.f){publish({center_,0,0});return;}
        // Historical evidence is a targeted subrange veto, not a second
        // general voicing detector. Recent support differs in source time
        // from the immutable YIN frame. Do not penalize valid fast notes.
        const float confidence=1.f-difference_[best];
        publish({center_,hz,std::clamp(confidence,0.f,1.f)});
    }
    double rate_=48000,fs_=8000,center_=0;
    float alpha_=0,low1_=0,low2_=0;
    int dec_=6,hop_=48,cursor_=0,filled_=0,decCount_=0,hopCount_=0,lag_=0,minLag_=0,maxLag_=0;
    unsigned count_=0,next_=0,revision_=0;bool running_=false;
    std::array<float,512> ring_{},frame_{};
    std::array<float,181> difference_{};
    std::array<Observation,16> observations_{};
};
}
