// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace armix::harmony {
// Experimental causal pitch-synchronous source-window candidate.
// Vowel waveforms are read at unity sample speed; pitch changes arise by
// re-spacing aligned source windows, rather than resampling their formants.
// Positive waveform peaks are approximate epochs, NOT proven glottal closures.
// This must pass actual singer A/B before acoustic release qualification.
// All state is fixed; no allocation, locks, FFT or IO in process().
template <std::size_t Capacity, int Voices>
class PitchSynchronousVoice final {
    static_assert(Capacity >= 4096 && (Capacity & (Capacity-1)) == 0);
    static_assert(Voices > 0 && Voices <= 8);
public:
    struct AdmissionTrace {
        std::uint64_t attempts=0,missingPeak=0,poolBlocked=0,supportRejected=0,admitted=0,clockResets=0;
        std::uint64_t adaptiveAttempts=0,adaptiveAccepted=0,adaptiveSites=0,localChecks=0,localAccepted=0;
    };
    struct Output { float sample=0.f; bool ready=false; float coverage=0.f; bool recovered=false; std::uint32_t recoverySites=0; };
    struct StereoOutput { float left=0.f,right=0.f; bool ready=false; float coverage=0.f; bool recovered=false; std::uint32_t recoverySites=0; };
    // At scheduling time the desired epoch is width-delay samples in
    // the past. Reserve the full +/- .46-period search plus rounding and
    // fractional refinement margin. This is a sufficient causal bound,
    // not a promise of available voiced landmarks at startup.
    static constexpr float minResonanceScale=.92f,maxResonanceScale=1.08f;
    static bool completeEpochWindow(float period,float ratio,float delay) noexcept {
        return std::isfinite(period)&&std::isfinite(ratio)&&std::isfinite(delay)&&
            period>=8.f&&ratio>=.49f&&ratio<=2.01f&&
            delay>=std::max(period,period/ratio)+.46f*period+3.f;
    }
    // Normalizing a nearly empty overlap can restore full amplitude to
    // an unsupported fragment. Fade only the correction contribution
    // near holes; a normally overlapped period has weight >= 1.
    static float overlapCoverage(float weight) noexcept {
        const float u=std::clamp((weight-.05f)*2.f,0.f,1.f);
        return u*u*(3.f-2.f*u);
    }
    // For every offset in [-width,+width], age equals
    // center-epoch+(1-scale)*offset. Prove the whole source window
    // before admission; no future or overwritten taps mid-grain.
    static bool fullGrainSupported(double center,double epoch,double width,
                                   float scale) noexcept {
        if(!std::isfinite(center)||!std::isfinite(epoch)||
           !std::isfinite(width)||!std::isfinite(scale)||width<=0.||
           scale<minResonanceScale||scale>maxResonanceScale)return false;
        const double spread=std::abs(1.-static_cast<double>(scale))*width;
        const double age=center-epoch;
        return epoch-width*scale>=0.&&age-spread>=2.&&
               age+spread<=static_cast<double>(Capacity-4);
    }
    // Four-point cubic fractional interpolation. The central two
    // samples are b,c and f is the fractional age. Exact integer taps.
    // This is bandwidth preservation, not a vocal-tract estimator.
    static float cubicTap(float a,float b,float c,float d,float f) noexcept {
        return b+.5f*f*((c-a)+f*((2.f*a-5.f*b+4.f*c-d)+
                              f*(3.f*(b-c)+d-a)));
    }
    // Offline tests only, read after process; no extra RT telemetry.
    double lastEpochForOfflineTests(int v) const noexcept {
        return v>=0&&v<Voices&&states_[static_cast<std::size_t>(v)].haveEpoch?
            states_[static_cast<std::size_t>(v)].lastEpoch:-1.;
    }
    void reset() noexcept { states_={}; }
    void resetVoice(int v) noexcept {
        if(v>=0&&v<Voices)states_[static_cast<std::size_t>(v)]={};
    }
    // time/writeIndex refer to the input sample just written to the ring.
    // fixedDelay retains the host's published latency; a singer-specific
    // arrival delay can be added without moving the original dry PCM.
    Output process(int v,std::uint64_t time,std::size_t writeIndex,
                   const std::array<float,Capacity>& input,
                   float sourcePeriod,float ratio,float fixedDelay,
                   float resonanceScale=1.f,bool continuous=true,bool supportAware=true,
                   bool phaseAware=true,bool admitNew=true,bool recoverEpoch=false,bool reuseFailedSearch=true,bool cubic=false,AdmissionTrace* trace=nullptr,bool adaptiveRecovery=false,bool localRecovery=false,bool reuseFreeSlot=true,bool resamplePitch=false,bool epochCoherence=false,bool stableSourceMark=false,bool compactOverlap=false,bool overlapPhaseEvidence=false,bool phaseMatchedRead=false) noexcept {
        const auto out=render<false>(v,time,writeIndex,input,input,input,
                                     sourcePeriod,ratio,fixedDelay,resonanceScale,continuous,supportAware,phaseAware,admitNew,recoverEpoch,reuseFailedSearch,cubic,trace,adaptiveRecovery,localRecovery,reuseFreeSlot,resamplePitch,epochCoherence,stableSourceMark,compactOverlap,overlapPhaseEvidence,phaseMatchedRead);
        return {out.left,out.ready,out.coverage,out.recovered,out.recoverySites};
    }

    // The detector selects one set of epochs. Both stereo channels use the
    // same windows, timing and normalization, with no lead COLOR filtering.
    StereoOutput processStereo(int v,std::uint64_t time,std::size_t writeIndex,
                   const std::array<float,Capacity>& epochs,
                   const std::array<float,Capacity>& left,
                   const std::array<float,Capacity>& right,
                   float sourcePeriod,float ratio,float fixedDelay) noexcept {
        return render<true>(v,time,writeIndex,epochs,left,right,
                            sourcePeriod,ratio,fixedDelay,1.f,false,false,false,true,false,true,false,nullptr,false,false,false,false,false,false,false,false,false);
    }
private:
    // Main's opt-in pitch resampling contract. Independent of RappSon's
    // source-mark/overlap policy and unchanged for existing callers.
    static bool resampledGrainSupported(double center,double epoch,double width,float scale) noexcept {
        if(!std::isfinite(center)||!std::isfinite(epoch)||!std::isfinite(width)||
           !std::isfinite(scale)||width<=0.||scale<.45f||scale>2.18f)return false;
        const double spread=std::abs(1.-static_cast<double>(scale))*width;
        const double age=center-epoch;
        return epoch-width*scale>=0.&&age-spread>=2.&&age+spread<=static_cast<double>(Capacity-4);
    }
    template <bool Stereo>
    StereoOutput render(int v,std::uint64_t time,std::size_t writeIndex,
                   const std::array<float,Capacity>& epochs,
                   const std::array<float,Capacity>& left,
                   const std::array<float,Capacity>& right,
                   float sourcePeriod,float ratio,float fixedDelay,
                   float resonanceScale,bool continuous,bool supportAware,bool phaseAware,bool admitNew,bool recoverEpoch,bool reuseFailedSearch,bool cubic,AdmissionTrace* trace,bool adaptiveRecovery,bool localRecovery,bool reuseFreeSlot,bool resamplePitch,bool epochCoherence,bool stableSourceMark,bool compactOverlap,bool overlapPhaseEvidence,bool phaseMatchedRead) noexcept {
        if(v<0||v>=Voices||!std::isfinite(sourcePeriod)||
           !std::isfinite(ratio)||!std::isfinite(fixedDelay)||
           sourcePeriod<8.f||sourcePeriod>3200.f||
           ratio<.49f||ratio>2.01f||(admitNew&&fixedDelay<sourcePeriod*1.2f)||
           (!admitNew&&(!continuous||!supportAware||Stereo)))
            return {};
        // Epoch-centered waveform dilation: target-center spacing owns F0;
        // the intra-grain read rate controls local spectral structure.
        // Freeze the rate per grain, never sweep a running source tap.
        // A stereo lead is always unity and remains bit-exact.
        auto& state=states_[static_cast<std::size_t>(v)];
        // A role can stop being called when disabled or the causal
        // lookback is insufficient. Never resume an abandoned schedule.
        if(continuous&&state.initialized&&time!=state.lastTime+1){if(trace)++trace->clockResets;state={};}
        state.lastTime=time;
        const double period=static_cast<double>(sourcePeriod);
        const double spacing=period/static_cast<double>(ratio);
        // Near unity, two target cycles already provide ample overlap.
        // Narrow only the redundant outer part of each window, reducing
        // summation of conflicting high-harmonic phases. At .85 spacing,
        // the midpoint of two raised-polynomial windows has total weight
        // > .85, above the full-coverage threshold .55. The old causal
        // support gate remains conservative. No tap dilation or new voice.
        const double width=resamplePitch?spacing:std::max(period,spacing)*(compactOverlap?
            1.-.15*std::clamp((.12-std::abs(double(ratio)-1.))/.06,0.,1.):1.);
        if(!state.initialized) {
            if(!admitNew)return {};
            state.initialized=true;
            state.nextCenter=static_cast<double>(time)+width;
            // Align mono backing *and* stereo lead to fractional epochs.
            // Integer-peak rounding previously induced a 1-sample phase
            // staircase on high soprano periods, heard as brittle buzz.
            const auto peak=findStableEpoch(epochs,time,writeIndex,
                state.nextCenter-fixedDelay,period,state.epochPolarity);
            if(peak>=0)
                state.nextCenter=refineEpoch(epochs,time,writeIndex,peak,
                    state.epochPolarity)+fixedDelay;
        }
        bool recovered=false;std::uint32_t recoverySites=0;
        // Advance at most two grains per sample, even on hostile period jumps.
        // Normal supported periods place >=4 samples between target marks.
        for(int scheduled=0;scheduled<2 &&
            static_cast<double>(time)+.0001>=state.nextCenter-width;++scheduled) {
            // A new epoch is not causal, but previously admitted windows
            // have full support. Keep the target clock and drain them.
            if(!admitNew){state.nextCenter+=spacing;continue;}
            if(trace)++trace->attempts;
            const double desired=state.nextCenter-static_cast<double>(fixedDelay);
            // Track a source landmark, not merely the largest sample
            // in an arbitrarily truncated search window. A predicted
            // period neighborhood avoids alternating vowel harmonics.
            std::int64_t peak=-1;
            if(continuous&&state.haveEpoch){
                const double predicted=state.lastEpoch+
                    std::round((desired-state.lastEpoch)/period)*period;
                if(std::abs(predicted-desired)<=.55*period){
                    // A repeated source cycle owns one landmark. Re-searching
                    // it can choose a different harmonic peak even though no
                    // new source cycle was requested by the synthesis clock.
                    if(stableSourceMark&&predicted==state.lastEpoch){
                        const auto previous=static_cast<std::int64_t>(std::llround(state.lastEpoch));
                        const double oldest=time>=Capacity-3?double(time-(Capacity-3)):0.;
                        if(previous>oldest+1.&&previous<double(time)-2.)peak=previous;
                    }
                    if(peak<0&&epochCoherence){
                        // Score actual shared target-time overlap, not two
                        // unrelated neighborhoods centred on the source marks.
                        // The previous admitted grain owns its frozen width/rate.
                        // Never use an inactive/stale grain or resampled tap.
                        double priorOffset=0.,candidateOffset=0.,overlapSpan=0.;
                        if(overlapPhaseEvidence&&!resamplePitch){
                            const auto& prior=state.grains[(state.nextSlot+state.grains.size()-1)%state.grains.size()];
                            const double delta=state.nextCenter-prior.center;
                            if(prior.active&&prior.source==state.lastEpoch&&prior.resonanceScale==1.f&&resonanceScale==1.f&&delta>0.){
                                const double lo=std::max(-prior.width,delta-width);
                                const double hi=std::min(prior.width,delta+width);
                                if(hi-lo>=.5*period){
                                    priorOffset=.5*(lo+hi);
                                    candidateOffset=priorOffset-delta;
                                    overlapSpan=std::min(.46*period,.45*(hi-lo));
                                }
                            }
                        }
                        peak=findCoherentPeak(epochs,time,writeIndex,state.lastEpoch,predicted,period,state.epochPolarity,stableSourceMark,priorOffset,candidateOffset,overlapSpan);
                    }
                    if(peak<0)
                        peak=findLocalEpoch(epochs,time,writeIndex,predicted,
                                        .24*period,state.epochPolarity,phaseAware);
                }
            }
            if(peak<0){
                if(continuous&&state.epochPolarity!=0)
                    peak=findLocalEpoch(epochs,time,writeIndex,desired,
                                        .56*period,state.epochPolarity);
                else
                    peak=findStableEpoch(epochs,time,writeIndex,desired,period,
                                         state.epochPolarity);
            }
            // The accepted F0 and delayed source waveform can temporarily
            // disagree during a note leap. A normal +/- .56P scan may
            // contain no same-polarity maximum. Only on such a miss, try
            // a bounded nearest-phase search; require a real local maximum
            // and the unchanged full-window safety proof below.
            bool rescue=false,adaptiveRescue=false,localRescue=false;
            if(peak<0&&recoverEpoch&&continuous&&supportAware&&state.haveEpoch&&
               state.epochPolarity!=0){
                // Bound displacement to 1.5 periods and 40% of the
                // actual prepared lookback including singer arrival.
                const double radius=std::min(1.5*period,.40*fixedDelay);
                if(radius>.56*period){
                    // The preceding wide scan proved the central +/- .56P
                    // contains no eligible maximum. Skip those candidate sites
                    // while retaining real neighbors, global scoring radius
                    // and strict chronological tie order.
                    peak=findLocalEpoch(epochs,time,writeIndex,desired,radius,
                                        state.epochPolarity,true,
                                        reuseFailedSearch?.56*period:0.,&recoverySites);
                    rescue=peak>=0;
                }
                // H28B: the nominal and expanded neighborhoods both
                // failed. A gross F0 underestimate of period can leave
                // the true landmark just outside the previous radius.
                // Only extend the already-failed search, never redo it.
                // A real peak, local variation and waveform similarity
                // to the last admitted epoch are required; no stale
                // waveform extrapolation through silence.
                if(peak<0&&(adaptiveRecovery||localRecovery)&&radius>.56*period){
                    const double extended=std::min({2.75*period,.55*fixedDelay,radius+512.});
                    if(extended>radius&&std::abs(desired-state.lastEpoch)<=3.5*period){
                        bool localOK=adaptiveRecovery;
                        if(!localOK){if(trace)++trace->localChecks;localOK=localPeriodicity(epochs,time,writeIndex,desired,period);}
                        if(localOK){
                        if(trace)++trace->adaptiveAttempts;
                        std::uint32_t sites=0;
                        const auto candidate=findLocalEpoch(epochs,time,writeIndex,desired,extended,
                            state.epochPolarity,true,radius,&sites);
                        if(trace)trace->adaptiveSites+=sites;
                        recoverySites+=sites;
                        if(candidate>=0&&similarEpoch(epochs,time,writeIndex,state.lastEpoch,
                              static_cast<double>(candidate),desired,period)){
                            peak=candidate;rescue=true;adaptiveRescue=true;localRescue=!adaptiveRecovery;
                        }
                        }
                    }
                }
            }
            if(peak>=0) {
                // Preserve the common path and summation order. On a
                // period contraction, an older wide grain can occupy the
                // circular cursor while a newer narrow grain has expired.
                // Scan only on collision, at most seven additional slots;
                // never overwrite an active or not-yet-started window.
                auto slot=state.nextSlot;
                const auto occupied=[&](std::size_t i) noexcept {
                    const auto& g=state.grains[i];
                    return g.active&&static_cast<double>(time)<g.center+g.width;
                };
                if(continuous&&occupied(slot)){
                    if(reuseFreeSlot){
                        for(std::size_t n=1;n<state.grains.size();++n){
                            const auto candidate=(slot+n)%state.grains.size();
                            if(!occupied(candidate)){slot=candidate;break;}
                        }
                    }
                    if(occupied(slot)){
                        if(trace)++trace->poolBlocked;
                        state.nextCenter+=spacing;
                        continue;
                    }
                }
                auto& grain=state.grains[slot];
                const double epoch=refineEpoch(
                    epochs,time,writeIndex,peak,state.epochPolarity);
                // Only at grain admission, reuse the already-computed
                // width; no duplicate per-sample division or scale check.
                float scale=1.f,gain=1.f;
                if constexpr(!Stereo){
                    if(std::isfinite(resonanceScale)&&
                       fixedDelay>=width+.46*period+3.)
                        scale=std::clamp(resonanceScale,minResonanceScale,maxResonanceScale);
                    // Slow local read reduces HIGH coherent overlap
                    // amplitude. Bounded static compensation, frozen per
                    // grain and weighted by its smooth overlap window.
                    if(resamplePitch) {
                        // Freeze local resampling rate per grain. Center spacing
                        // and tap progression agree, including octave-down.
                        scale=ratio*scale;
                    } else {
                        gain=1.f+1.5f*std::max(0.f,1.f-scale);
                        // Near unity, target centres are P/r apart while unity
                        // taps accumulate a phase mismatch (especially at high
                        // harmonics). Match the local tap rate to r only for
                        // neutral-colour correction. Taper continuously outside
                        // +/- 0.5 semitone; no large-shift formant displacement.
                        // Freeze once per admitted grain; existing support proof
                        // and overlap window remain authoritative.
                        if(phaseMatchedRead&&scale==1.f&&resonanceScale==1.f){
                            const float delta=std::abs(ratio-1.f);
                            const float u=std::clamp((.06f-delta)/.03f,0.f,1.f);
                            scale=1.f+(ratio-1.f)*u*u*(3.f-2.f*u);
                        }
                    }
                }
                const bool supported=resamplePitch?resampledGrainSupported(state.nextCenter,epoch,width,scale):
                    fullGrainSupported(state.nextCenter,epoch,width,scale);
                if(supportAware&&continuous&&!supported){
                    if(trace)++trace->supportRejected;
                    state.nextCenter+=spacing;
                    continue;
                }
                if(trace){++trace->admitted;if(adaptiveRescue)++trace->adaptiveAccepted;if(localRescue)++trace->localAccepted;}
                state.lastEpoch=epoch;state.haveEpoch=true;
                // A larger new width can admit a grain INSIDE its window.
                // Ramp only these late admissions from zero rather than
                // injecting nonzero weight into an existing overlap.
                const double late=static_cast<double>(time)-(state.nextCenter-width);
                const double fade=continuous&&late>1.?std::max(2.,period*.25):0.;
                grain={state.nextCenter,epoch,width,true,scale,gain,
                       static_cast<double>(time),fade>0.?1./fade:0.,supportAware&&continuous,
                       !Stereo&&cubic&&supportAware&&continuous&&epoch-width*scale>=1.};
                state.nextSlot=(slot+1)%state.grains.size();
                recovered|=rescue;
            }else if(trace)++trace->missingPeak;
            state.nextCenter+=spacing;
        }
        if(state.nextCenter+width<static_cast<double>(time))
            state.nextCenter=static_cast<double>(time)+width;
        float sumL=0.f,sumDifference=0.f,weight=0.f;
        bool remaining=false;
        for(auto& grain:state.grains) {
            if(!grain.active)continue;
            const double offset=static_cast<double>(time)-grain.center;
            const double u=offset/grain.width;
            if(u>=1.){grain.active=false;continue;}
            remaining=true;
            if(u<=-1.)continue;
            // Raised compact zero-slope window, avoiding per-sample trig.
            float w=static_cast<float>((1.-u*u)*(1.-u*u));
            if(grain.admissionInv>0.){
                const float a=static_cast<float>(std::min(1.,
                    (static_cast<double>(time)-grain.admitted)*grain.admissionInv));
                w*=a*a*(3.f-2.f*a);
            }
            if constexpr(Stereo){
                const auto pair=readStereoAt(left,right,time,writeIndex,
                                             grain.source+offset);
                sumL+=pair.left*w;
                sumDifference+=pair.right*w;
            }else{
                const double position=grain.source+offset*grain.resonanceScale;
                // An expanded source tap can exceed history at startup or
                // a hostile pitch jump. Do not count missing PCM as a
                // valid grain. Unity preserves the existing renderer exactly.
                if(!grain.supported&&(continuous||grain.resonanceScale!=1.f)&&
                   (time<2||position<0.||position>static_cast<double>(time-1)||
                    position<static_cast<double>(time>=Capacity-3?time-(Capacity-3):0)))
                    continue;
                const float sample=grain.cubic?readAtCubic(left,time,writeIndex,position):
                    grain.supported?readAtKnown(left,time,writeIndex,position):
                    readAt(left,time,writeIndex,position);
                sumL+=sample*(w*grain.resonanceGain);
            }
            weight+=w;
        }
        // Once all validated grains finish, discard the stale epoch clock.
        // The next safe sample starts a fresh phase search; no hidden tail.
        if(!admitNew&&!remaining){state={};return {};}
        if(weight<.05f)return {0.f,0.f,false,0.f,recovered,recoverySites};
        const float l=sumL/weight;
        if constexpr(Stereo){
            // Difference interpolated BEFORE accumulation: dual-mono
            // history is exactly zero side, irrespective of compiler FMA.
            const float r=sumDifference==0.f?l:l+sumDifference/weight;
            return {l,r,true};
        }
        return {l,0.f,true,supportAware&&continuous?overlapCoverage(weight):1.f,recovered,recoverySites};
    }
    struct Grain {
        double center=0.,source=0.,width=1.;bool active=false;
        float resonanceScale=1.f,resonanceGain=1.f;
        double admitted=0.,admissionInv=0.;
        bool supported=false,cubic=false;
    };
    struct State {
        std::array<Grain,8> grains{};
        double nextCenter=0.;
        std::size_t nextSlot=0;
        int epochPolarity=0; // stable sign throughout the voiced resynthesis run
        bool initialized=false,haveEpoch=false;
        std::uint64_t lastTime=0;
        double lastEpoch=0.;
    };
    // A fixed +3mV positive-peak threshold rejects quiet voiced periods and
    // asymmetric vowels, leaving holes in the high backing shifter. Select
    // the strongest signed source landmark once per voice and keep its sign
    // throughout the phrase, so polarity never flips between adjacent grains.
    // The caller's independent high-confidence pitch detector remains the
    // voiced/noise gate; this floor only excludes numerical silence.
    // The same <1-period scan and history bounds apply at every sample rate.
    static std::int64_t findStableEpoch(const std::array<float,Capacity>& input,
              std::uint64_t time,std::size_t writeIndex,
              double desired,double period,int& polarity) noexcept {
        const auto half=static_cast<std::int64_t>(std::ceil(period*.46));
        const auto center=static_cast<std::int64_t>(std::llround(desired));
        const auto oldest=static_cast<std::int64_t>(
            time>=Capacity-3?time-(Capacity-3):0);
        const auto newest=static_cast<std::int64_t>(time>1?time-1:0);
        const auto start=std::max(oldest,center-half);
        const auto end=std::min(newest,center+half);
        if(end<start)return -1;
        // Once a singer's epoch polarity is established, only that signed
        // landmark can win. The old scan still computed both extrema on
        // every grain. A sign-specific scan returns the identical first
        // winning sample (strict > tie rule), with one comparison per tap.
        constexpr float silenceFloor=1.e-5f;
        if(polarity!=0){
            float maximum=0.f;
            std::int64_t selected=-1;
            const float sign=polarity>0?1.f:-1.f;
            for(auto t=start;t<=end;++t){
                const auto age=static_cast<std::size_t>(
                    static_cast<std::int64_t>(time)-t);
                const float value=sign*input[(writeIndex+Capacity-age)&(Capacity-1)];
                if(value>maximum){maximum=value;selected=t;}
            }
            return maximum>=silenceFloor?selected:-1;
        }
        std::int64_t positive=-1,negative=-1;
        float maxPositive=0.f,maxNegative=0.f;
        for(auto t=start;t<=end;++t) {
            const auto age=static_cast<std::size_t>(
                static_cast<std::int64_t>(time)-t);
            const float value=input[(writeIndex+Capacity-age)&(Capacity-1)];
            if(value>maxPositive){maxPositive=value;positive=t;}
            if(-value>maxNegative){maxNegative=-value;negative=t;}
        }
        if(std::max(maxPositive,maxNegative)<silenceFloor)return -1;
        polarity=maxPositive>=maxNegative?1:-1;
        return polarity>0?
            (maxPositive>=silenceFloor?positive:-1):
            (maxNegative>=silenceFloor?negative:-1);
    }
    // One bounded scan with rolling neighbors; endpoints are candidates
    // only if their actual adjacent samples establish a local maximum.
    static std::int64_t findLocalEpoch(const std::array<float,Capacity>& input,
          std::uint64_t time,std::size_t writeIndex,double desired,
          double radius,int polarity,bool phaseAware=false,double excludedRadius=0.,
          std::uint32_t* visited=nullptr) noexcept {
        if(time<3||polarity==0)return -1;
        const auto oldest=static_cast<std::int64_t>(time>=Capacity-3?time-(Capacity-3):0);
        const auto newest=static_cast<std::int64_t>(time)-2;
        const auto center=static_cast<std::int64_t>(std::llround(desired));
        const auto half=static_cast<std::int64_t>(std::ceil(radius));
        const auto start=std::max(oldest+1,center-half),end=std::min(newest,center+half);
        if(end<start)return -1;
        const float sign=polarity>0?1.f:-1.f;
        float best=0.f;std::int64_t result=-1;
        const double invRadius=1./std::max(1.,radius);
        const auto scan=[&](std::int64_t first,std::int64_t last){
            if(last<first)return;
            if(visited)*visited+=static_cast<std::uint32_t>(last-first+1);
            auto ix=(writeIndex+Capacity-static_cast<std::size_t>(
                static_cast<std::int64_t>(time)-first))&(Capacity-1);
            float prev=sign*input[(ix+Capacity-1)&(Capacity-1)],cur=sign*input[ix];
            for(auto t=first;t<=last;++t){
                ix=(ix+1)&(Capacity-1);
                const float next=sign*input[ix];
                if(cur>=prev&&cur>next&&cur>1.e-5f){
                    const float score=phaseAware?cur*static_cast<float>(1.-.75*
                        std::min(1.,std::abs(static_cast<double>(t)-desired)*invRadius)):cur;
                    if(score>best){best=score;result=t;}
                }
                prev=cur;cur=next;
            }
        };
        if(excludedRadius>0.){
            const auto inner=static_cast<std::int64_t>(std::ceil(excludedRadius));
            scan(start,std::min(end,center-inner-1));
            scan(std::max(start,center+inner+1),end);
        }else scan(start,end);
        return result;
    }
    // Bounded, DC-invariant similarity of local source landmarks.
    // All three neighborhoods must be inside history. The nominal
    // neighborhood must contain varying PCM (not simply a DC offset
    // or silence). Twelve equally spaced taps, no heap or trig.
    // A current microphone confidence loss need not imply the delayed
    // singer source is unvoiced. For the weak-clock audition path only,
    // measure six bounded lag hypotheses on the actual delayed waveform.
    // This is evidence of periodicity, NOT a replacement F0 estimator.
    static bool localPeriodicity(const std::array<float,Capacity>& input,
          std::uint64_t time,std::size_t writeIndex,double desired,double period) noexcept {
        constexpr int n=24;
        const double half=.8*period;
        const double oldest=time>=Capacity-3?double(time-(Capacity-3)):0.;
        const double newest=double(time)-2.;
        if(desired-half<oldest||desired+half>newest)return false;
        std::array<double,n> x{};
        double sx=0.,xx=0.;
        for(int k=0;k<n;++k){
            x[k]=readAtKnown(input,time,writeIndex,desired+half*(2.*k/(n-1)-1.));
            sx+=x[k];xx+=x[k]*x[k];
        }
        xx-=sx*sx/n;
        if(xx<1.e-8)return false;
        for(double multiple:{.75,1.,1.5,2.,2.5,3.}){
            const double lag=multiple*period;
            if(desired-half-lag<oldest)continue;
            double sy=0.,yy=0.,xy=0.;
            for(int k=0;k<n;++k){
                const double y=readAtKnown(input,time,writeIndex,desired-lag+half*(2.*k/(n-1)-1.));
                sy+=y;yy+=y*y;xy+=x[k]*y;
            }
            yy-=sy*sy/n;xy-=sx*sy/n;
            if(yy>=std::max(1.e-8,xx*.1)&&yy<=10.*xx&&xy>0.&&xy*xy>=.7225*xx*yy)return true;
        }
        return false;
    }
    // Select a REAL local maximum. Arbitrary fractional waveform matches
    // can drift with the target clock and inadvertently cancel pitch
    // correction even when their local correlation looks excellent.
    // Keep the original phase-weighted peak on the single-candidate path.
    // Only ambiguous multi-peak periods need bounded waveform comparison.
    static std::int64_t findCoherentPeak(const std::array<float,Capacity>& input,
          std::uint64_t time,std::size_t writeIndex,double prior,double predicted,
          double period,int polarity,bool stableSourceMark,double priorOffset=0.,double candidateOffset=0.,double overlapSpan=0.) noexcept {
        if(time<3||polarity==0)return -1;
        const auto oldest=static_cast<std::int64_t>(time>=Capacity-3?time-(Capacity-3):0);
        const auto newest=static_cast<std::int64_t>(time)-2;
        const auto center=static_cast<std::int64_t>(std::llround(predicted));
        const double radius=.24*period;
        const auto half=static_cast<std::int64_t>(std::ceil(radius));
        const auto first=std::max(oldest+1,center-half),last=std::min(newest,center+half);
        if(last<first)return -1;
        const float sign=polarity>0?1.f:-1.f;
        struct Candidate {std::int64_t at=-1;float score=0;};
        std::array<Candidate,4> choices{};
        const double invRadius=1./std::max(1.,radius);
        auto ix=(writeIndex+Capacity-static_cast<std::size_t>(static_cast<std::int64_t>(time)-first))&(Capacity-1);
        float prev=sign*input[(ix+Capacity-1)&(Capacity-1)],cur=sign*input[ix];
        for(auto t=first;t<=last;++t){
            ix=(ix+1)&(Capacity-1);const float next=sign*input[ix];
            if(cur>=prev&&cur>next&&cur>1.e-5f){
                const float score=cur*static_cast<float>(1.-.75*std::min(1.,std::abs(double(t)-predicted)*invRadius));
                if(score>choices.back().score){
                    Candidate v{t,score};
                    for(auto& q:choices)if(v.score>q.score)std::swap(v,q);
                }
            }
            prev=cur;cur=next;
        }
        if(choices[1].at<0)return choices[0].at;
        constexpr int n=16;const double span=overlapSpan>0.?overlapSpan:(stableSourceMark?.46:.36)*period;
        prior+=priorOffset;
        if(prior-span<double(oldest)||prior+span>double(newest))return choices[0].at;
        std::array<float,n> x{};float sx=0,xx=0;
        for(int k=0;k<n;++k){const float a=readAtKnown(input,time,writeIndex,prior+span*(2.*k/(n-1)-1.));x[k]=a;sx+=a;xx+=a*a;}
        xx-=sx*sx/n;if(xx<1.e-9f)return choices[0].at;
        float best=.80f;std::int64_t chosen=-1;
        for(const auto& q:choices){
            if(q.at<0||q.score<.18f*choices[0].score)continue;
            const double at=refineEpoch(input,time,writeIndex,q.at,polarity)+candidateOffset;
            if(at-span<double(oldest)||at+span>double(newest))continue;
            float sy=0,yy=0,xy=0;
            for(int k=0;k<n;++k){const float y=readAtKnown(input,time,writeIndex,at+span*(2.*k/(n-1)-1.));sy+=y;yy+=y*y;xy+=x[k]*y;}
            yy-=sy*sy/n;xy-=sx*sy/n;
            if(yy<xx*.20f||yy>xx*5.f||xy<=0.f)continue;
            const float score=xy*xy/(xx*yy);
            if(score>best){best=score;chosen=q.at;if(score>.985f&&!stableSourceMark)break;}
        }
        return chosen>=0?chosen:choices[0].at;
    }
    static bool similarEpoch(const std::array<float,Capacity>& input,
          std::uint64_t time,std::size_t writeIndex,double prior,double candidate,
          double desired,double period) noexcept {
        constexpr int n=12;
        const double radius=.36*period;
        const double oldest=time>=Capacity-3?double(time-(Capacity-3)):0.;
        const double newest=double(time)-2.;
        if(std::min({prior,candidate,desired})-radius<oldest||
           std::max({prior,candidate,desired})+radius>newest)return false;
        double sx=0.,sy=0.,sz=0.,xx=0.,yy=0.,zz=0.,xy=0.;
        for(int k=0;k<n;++k){
            const double offset=radius*(2.*k/(n-1)-1.);
            const double x=readAtKnown(input,time,writeIndex,prior+offset);
            const double y=readAtKnown(input,time,writeIndex,candidate+offset);
            const double z=readAtKnown(input,time,writeIndex,desired+offset);
            sx+=x;sy+=y;sz+=z;xx+=x*x;yy+=y*y;zz+=z*z;xy+=x*y;
        }
        xx-=sx*sx/n;yy-=sy*sy/n;zz-=sz*sz/n;xy-=sx*sy/n;
        if(xx<1.e-9||yy<std::max(1.e-9,xx*.0025)||zz<std::max(1.e-9,xx*.0025))return false;
        return xy>0.&&xy*xy>=.64*xx*yy;
    }
    static double refineEpoch(const std::array<float,Capacity>& input,
          std::uint64_t time,std::size_t writeIndex,std::int64_t peak,
          int polarity) noexcept {
        const auto age=time-static_cast<std::uint64_t>(peak);
        if(age<2||age>=Capacity-3||peak==0)return static_cast<double>(peak);
        const auto i=(writeIndex+Capacity-age)&(Capacity-1);
        const float sign=polarity<0?-1.f:1.f;
        const float a=sign*input[(i+Capacity-1)&(Capacity-1)];
        const float b=sign*input[i];
        const float c=sign*input[(i+1)&(Capacity-1)];
        const float curvature=a-2.f*b+c;
        if(b<a||b<c||curvature>=-1.e-6f)return static_cast<double>(peak);
        return static_cast<double>(peak)+
            std::clamp(.5f*(a-c)/curvature,-.5f,.5f);
    }
    static float readAt(const std::array<float,Capacity>& input,
          std::uint64_t time,std::size_t writeIndex,double position) noexcept {
        if(time<2||position<0.||position>static_cast<double>(time-1)||
           position<static_cast<double>(
               time>=Capacity-3?time-(Capacity-3):0))return 0.f;
        return readAtKnown(input,time,writeIndex,position);
    }
    static float readAtKnown(const std::array<float,Capacity>& input,
          std::uint64_t time,std::size_t writeIndex,double position) noexcept {
        const double age=static_cast<double>(time)-position;
        const auto whole=static_cast<std::size_t>(age);
        const float fractional=static_cast<float>(
            age-static_cast<double>(whole));
        const auto index=(writeIndex+Capacity-whole)&(Capacity-1);
        return input[index]*(1.f-fractional)+
               input[(index+Capacity-1)&(Capacity-1)]*fractional;
    }
    static float readAtCubic(const std::array<float,Capacity>& input,
          std::uint64_t time,std::size_t writeIndex,double position) noexcept {
        // Admission requires age >=2, <= Capacity-4 and position >=1
        // throughout the grain, proving both additional neighbors.
        const double age=static_cast<double>(time)-position;
        const auto whole=static_cast<std::size_t>(age);
        const float f=static_cast<float>(age-static_cast<double>(whole));
        const auto i=(writeIndex+Capacity-whole)&(Capacity-1);
        return cubicTap(input[(i+1)&(Capacity-1)],input[i],
                        input[(i+Capacity-1)&(Capacity-1)],
                        input[(i+Capacity-2)&(Capacity-1)],f);
    }
    struct StereoTap {float left=0.f,right=0.f;}; // right stores R-L
    static StereoTap readStereoAt(const std::array<float,Capacity>& left,
          const std::array<float,Capacity>& right,std::uint64_t time,
          std::size_t writeIndex,double position) noexcept {
        if(time<2||position<0.||position>static_cast<double>(time-1)||
           position<static_cast<double>(
               time>=Capacity-3?time-(Capacity-3):0))return {};
        const double age=static_cast<double>(time)-position;
        const auto whole=static_cast<std::size_t>(age);
        const float f=static_cast<float>(age-static_cast<double>(whole));
        const auto a=(writeIndex+Capacity-whole)&(Capacity-1);
        const auto b=(a+Capacity-1)&(Capacity-1);
        const float la=left[a],lb=left[b];
        return {la*(1.f-f)+lb*f,
                (right[a]-la)*(1.f-f)+(right[b]-lb)*f};
    }
    std::array<State,Voices> states_{};
};
} // namespace armix::harmony
