// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "PitchTracker.h"
#include "EnginePort.h"
#include "MotionClock.h"
#include "CreativeFx.h"
#include "VocalQuality.h"
#include "../../../engine/builtin_fx/HarmonyPitchSynchronous.h"
#include "VoiceContinuity.h"
#include "NoteDecision.h"
#include "TimedNoteIntent.h"
#include "ArticulationGuard.h"
#include <limits>
#include <type_traits>

namespace rappson::dsp {
enum class LatencyMode {live20,balanced32,creative48,fast12};
enum class QualityMode {legacy,advanced};
// Compile-time topology selection: old projects keep the full compatibility
// engine; the isolated focused core has no creative buffers or secondary voices.
template<bool Creative,bool PhraseAware=false,bool Transitions=false,bool CoherentSeam=false,bool HighRegister=false,bool TimedIntent=false,bool UnifiedSeam=false,bool Articulation=false,bool LazyFormant=false,bool PeriodicTransient=false,bool HarmonicEvidence=false,bool EpochCoherence=false,bool BoundaryGuard=false,bool CentredEvidence=false,bool SpectralEvidence=false,bool StableSourceMark=false,bool CompactOverlap=false,bool ContinuousRenderPeriod=false,bool OverlapPhaseEvidence=false,bool CentreSourcePeriod=false,bool PhaseMatchedRead=false> class EngineCore final {
    struct NoCreativeMotion {};
    struct NoCreativeRack {};
    static constexpr int voiceCount=Creative?3:1;
public:
    using LatencyMode=dsp::LatencyMode;
    using QualityMode=dsp::QualityMode;
    struct Telemetry {float inputHz=0,confidence=0,correctionCents=0,inputPeak=0,outputPeak=0;
        int targetNote=-1,learnedPitchClass=-1;unsigned motionStep=0;bool voiced=false,limited=false;};
    bool prepare(double rate,LatencyMode mode=LatencyMode::balanced32,QualityMode quality=QualityMode::legacy){
        if(!std::isfinite(rate)||rate<32000||rate>192000)return false;
        rate_=rate;advanced_=quality==QualityMode::advanced;
        const double ms=mode==LatencyMode::fast12?12.:mode==LatencyMode::live20?20.:mode==LatencyMode::creative48?48.:32.;
        latency_=static_cast<unsigned>(std::lround(rate*ms*.001));
        tracker_.prepare(rate,mode==LatencyMode::fast12?PitchTracker::Analysis::fastHigh:
            mode==LatencyMode::live20?PitchTracker::Analysis::live:PitchTracker::Analysis::balanced,advanced_,HighRegister,HarmonicEvidence,CentredEvidence,SpectralEvidence);
        if constexpr(Creative){motion_.prepare(rate);fx_.prepare(rate);}
        for(auto& seam:seams_)seam.prepare(rate);
        for(auto& energy:energy_)energy.prepare(rate);
        controlPeriod_=std::max(1u,static_cast<unsigned>(std::lround(rate*.001)));
        if(advanced_){formant_.prepare(rate);contour_.prepare(rate/controlPeriod_);transient_.prepare(rate);}
        if constexpr(PhraseAware)noteDecision_.prepare(rate/controlPeriod_);
        if constexpr(Articulation)articulation_.prepare(rate);
        alpha_=coefficient(rate,5);topologyStep_=1.f/static_cast<float>(rate*.004);
        reset();return true;
    }
    // Non-RT prepare/reset only. Audio-owner process and MIDI trigger are single-thread.
    void reset() noexcept {
        mid_={};leftHistory_={};rightHistory_={};shifter_.reset();tracker_.reset();
        if constexpr(Creative){motion_.reset();fx_.reset();}
        for(auto& s:seams_)s.reset();
        for(auto& energy:energy_)energy.reset();
        formant_.reset();contour_.reset();transient_.reset();formantRatio_=1.f;
        if constexpr(Articulation)articulation_.reset();
        time_=0;revision_=0;controlCount_=0;period_=0;correction_=0;noteAge_=0;targetNote_=-1;wasVoiced_=false;
        noteDecision_.reset();unvoicedTicks_=0;leadActivity_.reset();leadActive_=false;
        glideAnchor_=0;glideHolding_=false;
        timedIntent_.reset();timedGlide_=0;cachedHz_=cachedMidi_=0;periodConflict_=false;
        telemetry_={};histogram_={};learning_=false;pendingMidi_=false;plans_={};drains_={};heldMotion_=0;
        params_=PreviewPort().capture();
        if constexpr(!Creative){params_[index(Param::fxOn)]=0;params_[index(Param::play)]=0;}
        configure(params_,true);prepared_=latency_>0;
    }
    // Opt-in for the built-in mixer only; compatibility and standalone
    // engines retain the previous correction law.
    void setNaturalTransitionSmoothing(bool enabled) noexcept {naturalTransitionSmoothing_=enabled;}
    // Development A/B only: native host leaves this disabled pending rendered PCM qualification.
    void setNaturalPeriodicCentreCorrection(bool enabled) noexcept {naturalPeriodicCentreCorrection_=enabled;}
    unsigned latencySamples() const noexcept {return latency_;}
    std::size_t preparedStorageBytes() const noexcept {
        if constexpr(Creative)return sizeof(*this)+fx_.heapBytes();
        return sizeof(*this);
    }
    static bool acceptsSnapshot(const Snapshot& s) noexcept {
        if(!validSnapshot(s))return false;
        if constexpr(!Creative)return s[index(Param::fxOn)]==0.f&&s[index(Param::play)]==0.f;
        return true;
    }
    const Telemetry& telemetry() const noexcept {return telemetry_;} // audio owner/offline only
    void triggerMidi() noexcept {if constexpr(Creative)pendingMidi_=true;}
    void process(float* left,float* right,int frames,const ParameterMailbox& mailbox,double bpm=120.) noexcept {
        if(!prepared_||!left||frames<=0)return;
        Snapshot next{};
        if(mailbox.read(next,revision_)){
            if constexpr(Creative)configure(next,time_==0);
            else if(acceptsSnapshot(next))configure(next,time_==0);
        }
        processPrepared(left,right,frames,bpm);
    }
    // For offline or future host adapter; caller provides a coherent validated
    // snapshot. Configure does not allocate and topology changes fade through dry.
    void setParameters(const Snapshot& s) noexcept {static_cast<void>(trySetParameters(s));}
    bool trySetParameters(const Snapshot& s) noexcept {if(!acceptsSnapshot(s))return false;configure(s,time_==0);return true;}
    void processPrepared(float* left,float* right,int frames,double bpm=120.) noexcept {
        if(!prepared_||!left||frames<=0)return;
        bpm=std::isfinite(bpm)?std::clamp(bpm,30.,300.):120.;
        const bool stereo=right&&right!=left;
        for(int i=0;i<frames;++i){
            const float l=finiteSample(left[i]),r=stereo?finiteSample(right[i]):l;
            const auto result=sample(l,r,bpm);
            left[i]=stereo?result.l:.5f*(result.l+result.r);if(stereo)right[i]=result.r;
        }
    }
private:
    static constexpr std::size_t capacity=32768,mask=capacity-1;
    using Shifter=armix::harmony::PitchSynchronousVoice<capacity,voiceCount>;
    float get(Param p)const noexcept{return params_[index(p)];}
    bool enabled(Param p)const noexcept{return get(p)>.5f;}
    float x(unsigned i)const noexcept{return axes_[i].value;}
    float y(unsigned i)const noexcept{return axes_[i+7].value;}
    void configure(const Snapshot& s,bool initial) noexcept {
        params_=s;noteMask_=0;
        for(unsigned i=0;i<12;++i)if(enabled(offset(Param::note0,i)))noteMask_|=1u<<i;
        if constexpr(Creative){
        pendingTopology_=static_cast<unsigned>(get(Param::fxOrder));
        if(initial){topology_=pendingTopology_;topologyFade_=1.f;}
        const bool fxOn=enabled(Param::fxOn),solo=enabled(Param::solo);
        const auto selected=static_cast<unsigned>(get(Param::fxSelected));
        for(unsigned i=0;i<7;++i){
            const float target=fxOn&&enabled(offset(Param::fx0,i))&&(!solo||selected==i)?1.f:0.f;
            if(initial)fxMix_[i].init(target,alpha_);else fxMix_[i].target=target;
        }
        for(unsigned i=0;i<4;++i){
            const float target=get(offset(Param::mix0,i))*.01f;
            if(initial)slotMix_[i].init(target,alpha_);else slotMix_[i].target=target;
        }
        }
        const float mix=enabled(Param::bypass)?0.f:get(Param::mix)*.01f;
        const float gain=enabled(Param::bypass)?1.f:std::pow(10.f,get(Param::output)*.05f);
        if(initial){wet_.init(mix,alpha_);gain_.init(gain,alpha_);motionAmount_.init(0.f,alpha_);}
        else {wet_.target=mix;gain_.target=gain;}
        if constexpr(Creative){
        for(unsigned i=0;i<7;++i){
            const auto vx=get(offset(Param::fxX0,i)),vy=get(offset(Param::fxY0,i));
            if(initial){axes_[i].init(vx,alpha_);axes_[i+7].init(vy,alpha_);}
            else{axes_[i].target=vx;axes_[i+7].target=vy;}
        }
        fx_.configure(y(1),y(3),y(4));
        }
        if(enabled(Param::learn)&&!learning_)histogram_={};
        learning_=enabled(Param::learn);
    }
    void observe() noexcept {
        const auto at=static_cast<double>(time_)-latency_;
        float renderHz=0.f;
        const auto o=[&]() noexcept {
            if constexpr(ContinuousRenderPeriod)return tracker_.atWithRenderPeriod(at,renderHz);
            else return tracker_.at(at);
        }();
        const bool voiced=o.hz>0&&o.confidence>=.84f;
        telemetry_.voiced=voiced;telemetry_.inputHz=voiced?o.hz:0;telemetry_.confidence=o.confidence;
        if(!voiced){
            periodConflict_=false;
            noteDecision_.interrupt();
            if constexpr(TimedIntent){timedIntent_.interrupt();timedGlide_=0;}
            if constexpr(Transitions)glideHolding_=false;
            // Short confidence holes do not reset the musical correction
            // state. Admission still stops immediately on every unvoiced tick.
            if(++unvoicedTicks_>=12u){
                unvoicedTicks_=12u;noteDecision_.reset();
                if constexpr(TimedIntent)timedIntent_.reset();
                if(advanced_)contour_.reset();
                targetNote_=-1;noteAge_=0;correction_=0;wasVoiced_=false;
                glideHolding_=false;glideAnchor_=0;
            }
            telemetry_.targetNote=-1;telemetry_.correctionCents=0;return;
        }
        unvoicedTicks_=0;
        // Musical intent consumes distinct original observations, while grain
        // spacing follows a locally continuous source period. Never interpolate
        // across a voicing hole or note jump (the tracker owns that proof).
        period_=static_cast<float>(rate_)/(renderHz>0.f?renderHz:o.hz);
        float midi;
        int target;
        if constexpr(TimedIntent){
            // Repeated observations still advance the continuous command
            // clock, but do not redo the logarithm or the note search.
            if(o.hz!=cachedHz_){cachedHz_=o.hz;cachedMidi_=69.f+12.f*std::log2(o.hz/440.f);}
            midi=cachedMidi_;
            target=timedIntent_.update(o.at/rate_,midi,noteMask_,o.confidence,advanced_?get(Param::humanize)*.01f:0.f,naturalTransitionSmoothing_);
        }else{
            midi=69.f+12.f*std::log2(o.hz/440.f);
            const int proposed=nearestNote(midi,noteMask_);
            if constexpr(PhraseAware)target=noteDecision_.update(midi,proposed,noteMask_,o.confidence,6u,advanced_?get(Param::humanize)*.01f:0.f);
            else target=noteDecision_.update(midi,proposed,noteMask_,o.confidence,6u);
        }
        const bool newNote=target!=targetNote_||!wasVoiced_;
        if(newNote)noteAge_=0;else noteAge_=std::min(noteAge_+controlPeriod_,static_cast<unsigned>(rate_*2.));
        targetNote_=target;wasVoiced_=true;
        const float age=static_cast<float>(noteAge_/rate_);
        const float sustain=std::clamp((age-.08f)*5.f,0.f,1.f)*get(Param::humanize)*.01f;
        const float modulation=advanced_?contour_.update(midi,newNote,get(Param::humanize)*.01f,std::clamp((age-.06f)*8.f,0.f,1.f)):0.f;
        float desired=enabled(Param::tune)?(advanced_?(static_cast<float>(target)-midi)*(1.f-.20f*sustain)+modulation:(static_cast<float>(target)-midi)*(1.f-.82f*sustain)):0.f;
        if constexpr(TimedIntent)if(advanced_&&enabled(Param::tune)){
            desired=centredCorrection(static_cast<float>(target),midi,modulation);
            if(naturalTransitionSmoothing_&&naturalPeriodicCentreCorrection_&&get(Param::humanize)>75.f){
                float centre=0.f;
                if(timedIntent_.stableOrnamentCentre(centre)){
                    const float natural=std::min(1.f,(get(Param::humanize)-75.f)*.1f);
                    desired=blend(desired,static_cast<float>(target)-centre,natural);
                }
            }
        }
        if constexpr(Transitions){
            float glideAmount=noteDecision_.glide();
            if constexpr(TimedIntent){
                const float dt=static_cast<float>(controlPeriod_/rate_);
                timedGlide_+=std::clamp((timedIntent_.gliding()?1.f:0.f)-timedGlide_,-dt/.012f,dt/.006f);
                glideAmount=timedGlide_;
            }
            const float glide=advanced_&&enabled(Param::tune)?glideAmount*get(Param::humanize)*.01f:0.f;
            if(glide>0.f){if(!glideHolding_){
                    if constexpr(TimedIntent)glideAnchor_=timedIntent_.glideAnchor();else glideAnchor_=correction_;
                    glideHolding_=true;}
                desired=blend(desired,glideAnchor_,glide);
            }else glideHolding_=false;
        }
        if constexpr(BoundaryGuard)if(advanced_&&enabled(Param::tune)&&get(Param::humanize)>=30.f){
            // When both adjacent semitones are legal, an observed note
            // near their midpoint contains insufficient local information
            // to justify a full snap. Soften only this narrow ambiguity
            // band, never override a user-excluded scale note or Hard Lock.
            const int lower=static_cast<int>(std::floor(midi));
            const unsigned lo=static_cast<unsigned>((lower%12+12)%12),hi=(lo+1u)%12u;
            if((noteMask_&(1u<<lo))&&(noteMask_&(1u<<hi))&&(target==lower||target==lower+1)){
                const float margin=std::abs(midi-static_cast<float>(lower)-.5f);
                const float u=std::clamp(margin/.055f,0.f,1.f);
                desired*=.15f+.85f*u*u*(3.f-2.f*u);
            }
        }
        if constexpr(BoundaryGuard){
            // A stale musical target and a suddenly different detected
            // period must not drive a multi-semitone automatic pitch shift.
            // Respect explicitly sparse scales: compare against the closest
            // legal note, not a fixed chromatic ceiling. Glides within the
            // normal local tuning range retain their existing trajectory.
            periodConflict_=false;
            if(advanced_&&enabled(Param::tune)){
                const float distance=std::abs(midi-static_cast<float>(target));
                if(distance>1.5f){
                    const float nearest=std::abs(midi-static_cast<float>(nearestNote(midi,noteMask_)));
                    periodConflict_=distance>nearest+1.25f;
                }
                if(periodConflict_)desired=0.f;
            }
        }
        const float tau=get(Param::retune)*.001f+.001f+(advanced_?.025f:.12f)*sustain;
        const float a=1.f-std::exp(-static_cast<float>(controlPeriod_/rate_)/tau);
        const float step=a*(desired-correction_);
        if constexpr(TimedIntent){
            const float natural=std::clamp((get(Param::humanize)-75.f)*.1f,0.f,1.f);
            if(naturalTransitionSmoothing_&&advanced_&&enabled(Param::tune)&&natural>0.f){
                // Limit the slope of the correction command, not the sung
                // pitch. A 5 Hz vibrato of +/-30 cents is below this bound.
                // No new lookahead or change to target note/scale selection.
                const float limit=24.f*static_cast<float>(controlPeriod_/rate_);
                correction_+=blend(step,std::clamp(step,-limit,limit),natural);
            }else correction_+=step;
        }else correction_+=step;
        telemetry_.targetNote=target;telemetry_.correctionCents=100.f*correction_;
        if(learning_){
            const auto pc=static_cast<unsigned>((static_cast<int>(std::lround(midi))%12+12)%12);
            histogram_[pc]+=o.confidence;
            telemetry_.learnedPitchClass=static_cast<int>(std::max_element(histogram_.begin(),histogram_.end())-histogram_.begin());
        }
    }
    // Bounded, voiced-only power matching for large creative shifts.
    // No gain adaptation on silence, weak grains, near-unity tuning or duet.
    // Energy statistics use the latency-aligned dry source. The correction
    // operates before the coverage-aware residual seam.
    struct VoiceEnergy {
        float source=0,wet=0,gain=1,target=1,a=0,smooth=0;
        unsigned count=0,hold=0,step=1,tick=0;
        void prepare(double rate) noexcept {
            a=coefficient(rate,20);smooth=coefficient(rate,22);
            hold=static_cast<unsigned>(rate*.025);step=std::max(1u,static_cast<unsigned>(rate*.001));reset();
        }
        void reset() noexcept {source=wet=0;gain=target=1;count=tick=0;}
        float process(float dry,float rendered,bool trusted,float strength) noexcept {
            if(trusted&&strength>.001f){
                source=flush(source+a*(dry*dry-source));
                wet=flush(wet+a*(rendered*rendered-wet));
                if(count<hold)++count;
                if(tick==0){
                    target=1;
                    if(count>=hold&&source>1.e-7f&&wet>1.e-8f){
                        const float ratio=std::sqrt(source/wet);
                        target=blend(1.f,std::clamp(ratio,.80f,1.65f),strength);
                    }
                    tick=step;
                }
                --tick;
            }else {
                count=0;tick=0;source=wet=0;target=1;
            }
            gain+=smooth*(target-gain);
            // Gain is bounded above; never hard-limit ordinary tune output.
            return rendered*gain;
        }
    };
    struct VoicePlan {float ratio=1,resonance=1,delay=0,energyStrength=0,period=0;unsigned tail=0;bool valid=false,limited=false;};
    struct Drain {VoicePlan last{};std::uint64_t until=0;};
    VoicePlan plan(float semitones,float resonance,int voice)const noexcept {
        VoicePlan p{};p.resonance=resonance;
        p.delay=static_cast<float>(latency_)+(voice==2?static_cast<float>(rate_*.006):0.f);
        if(!telemetry_.voiced||period_<8.f||period_>3200.f)return p;
        if constexpr(BoundaryGuard)if(periodConflict_)return p;
        if(voice==0&&enabled(Param::tune)){
            if(!leadActive_)return p;
        }else if(voice!=2&&std::abs(semitones)<.002f&&std::abs(resonance-1.f)<.002f)return p;
        p.ratio=std::exp2(std::clamp(semitones,-12.f,12.f)/12.f);
        p.limited=std::abs(semitones)>12.f;
        float sourcePeriod=period_;
        if constexpr(CentreSourcePeriod)if(advanced_&&voice==0&&std::abs(semitones)<=1.f){
            // Admission is at the grain leading edge; the source
            // landmark belongs at its centre. Only consume already
            // bracketed observations, within the local voiced contour.
            const double at=static_cast<double>(time_)-latency_;
            const double lead=std::max(period_,period_/p.ratio);
            const float hz=tracker_.renderHzAtCentre(at+lead,static_cast<float>(rate_)/period_);
            if(hz>0.f){
                sourcePeriod=static_cast<float>(rate_)/hz;
                // Preserve requested target-centre spacing: this is a
                // source landmark correction, not a second note decision.
                p.ratio*=sourcePeriod/period_;
            }
        }
        if(!Shifter::completeEpochWindow(sourcePeriod,p.ratio,p.delay)){
            const float available=p.delay-.46f*sourcePeriod-3.f;
            if(available>=sourcePeriod)p.ratio=std::max(p.ratio,sourcePeriod/available);
            p.limited=true;
        }
        p.valid=Shifter::completeEpochWindow(sourcePeriod,p.ratio,p.delay);
        p.period=sourcePeriod;
        if(p.valid)p.tail=static_cast<unsigned>(std::ceil(2.f*std::max(sourcePeriod,sourcePeriod/p.ratio)))+3u;
        p.energyStrength=voice==2?0.f:std::clamp((std::abs(semitones)-1.f)*.25f,0.f,1.f);
        return p;
    }
    float renderVoice(int voice,float dry,float mix,float seamMix=1.f) noexcept {
        const auto i=static_cast<std::size_t>(voice);
        auto& seam=seams_[i];auto& drain=drains_[i];
        const auto& p=plans_[i];
        bool admit=p.valid&&mix>.0001f;
        if constexpr(Articulation)if(advanced_&&!articulation_.admit())admit=false;
        if(admit){
            drain.last=p;
            // A previous wider grain may still be active. Never shorten its
            // proven lifetime on a pitch jump. No new grains during release.
            drain.until=std::max(drain.until,time_+p.tail);
        }
        bool ready=false;float tuned=dry,coverage=0;
        if(admit||time_<drain.until){
            const auto& q=admit?p:drain.last;
            const auto result=shifter_.process(voice,time_,static_cast<std::size_t>(time_)&mask,mid_,q.period,q.ratio,q.delay,
                q.resonance,true,true,true,admit,true,true,true,nullptr,false,true,true,false,EpochCoherence&&advanced_,StableSourceMark&&advanced_,CompactOverlap&&advanced_,OverlapPhaseEvidence&&advanced_,PhaseMatchedRead&&advanced_&&enabled(Param::formant));
            ready=result.ready;tuned=result.sample;coverage=result.coverage;
        }
        if(mix>.0001f&&p.limited)telemetry_.limited=true;
        tuned=energy_[i].process(dry,tuned,admit&&ready&&coverage>.70f&&telemetry_.confidence>.88f,p.energyStrength);
        // Existing supported grains drain during a voiced/plan/mix edge.
        // For a disabled voice the envelope releases while its outer FX
        // mix already fades. Coverage zero is exact latency-aligned dry.
        if constexpr(UnifiedSeam){
            if(advanced_)tuned=formant_.process(tuned,ready&&telemetry_.voiced);
            return seam.process(dry,tuned,ready,admit,coverage,seamMix);
        }
        return seam.process(dry,tuned,ready,admit,coverage,1.f);
    }
    Stereo sample(float l,float r,double bpm) noexcept {
        const auto wi=static_cast<std::size_t>(time_)&mask;
        const float input=.5f*(l+r);
        mid_[wi]=input;leftHistory_[wi]=l;rightHistory_[wi]=r;
        tracker_.push(input,time_,static_cast<unsigned>(get(Param::input)));
        const bool controlTick=controlCount_==0;
        if(controlTick){observe();controlCount_=controlPeriod_;}
        --controlCount_;
        const bool voiced=telemetry_.voiced;
        MotionClock::Position pos{};
        if constexpr(Creative){
            motion_.update(enabled(Param::play),static_cast<unsigned>(get(Param::trigger)),voiced,pendingMidi_);
            pendingMidi_=false;
            pos=motion_.tick(enabled(Param::sync)?bpm:120.,static_cast<unsigned>(get(Param::rate)),get(Param::gate)*.01f,enabled(Param::motionLoop));
        }
        telemetry_.motionStep=pos.step;telemetry_.limited=false;
        const auto di=(wi+capacity-latency_)&mask;
        const Stereo dry=time_>=latency_?Stereo{leftHistory_[di],rightHistory_[di]}:Stereo{};
        const float dryMid=.5f*(dry.l+dry.r),drySide=.5f*(dry.l-dry.r);
        std::array<float,7> f{};
        if constexpr(Creative){for(unsigned n=0;n<7;++n)f[n]=fxMix_[n].tick();for(auto& axis:axes_)axis.tick();}
        if(controlTick){
            float base=correction_,pitchFx=0.f,throat=100.f;
            if constexpr(Creative){base=correction_+x(0)*f[0];pitchFx=f[0];throat=y(0);}
            const float resonance=advanced_?1.f:std::clamp(1.f+pitchFx*(throat-100.f)*.0016f+
                (enabled(Param::formant)?0.f:base*.0066667f),.92f,1.08f);
            if constexpr(Creative){
                if(pos.active&&voiced){
                    heldMotion_=get(offset(Param::step0,pos.step));
                    if(enabled(Param::scaleLock)&&targetNote_>=0)
                        heldMotion_=static_cast<float>(nearestNote(static_cast<float>(targetNote_)+heldMotion_,noteMask_)-targetNote_);
                }
            }
            if(advanced_)formantRatio_=std::clamp(1.f+pitchFx*(100.f/std::max(50.f,throat)-1.f),.5f,2.f)*
                (enabled(Param::formant)?1.f:std::exp2(std::clamp(base,-12.f,12.f)/12.f));
            if constexpr(TimedIntent){
                // A short uncertain observation may interrupt new grain admission,
                // but need not discard the near-unity hysteresis state.
                if(voiced||unvoicedTicks_>=12u||!enabled(Param::tune))leadActive_=leadActivity_.update(base,resonance,voiced&&enabled(Param::tune));
            }else leadActive_=leadActivity_.update(base,resonance,voiced&&enabled(Param::tune));
            plans_[0]=plan(base,resonance,0);
            if constexpr(Articulation)if(advanced_){
                const bool draining=time_<drains_[0].until;
                articulation_.observe(mid_,time_,latency_,plans_[0].valid?period_:drains_[0].last.period,plans_[0].valid||draining);
            }
            if constexpr(Creative){
                plans_[1]=plan(base+heldMotion_,resonance,1);
                plans_[2]=plan(base+x(2)*.01f,resonance,2);
                fx_.configure(y(1),y(3),y(4));
            }
        }
        float seamMix=1.f;
        if constexpr(UnifiedSeam){
            seamMix=wet_.tick();
            if(advanced_){
                if constexpr(PeriodicTransient)seamMix*=transient_.process(dryMid,articulation_.stablePeriodic());
                else seamMix*=transient_.process(dryMid);
                formant_.analyse(dryMid,voiced,formantRatio_);
            }
            if constexpr(Articulation)if(advanced_)seamMix*=articulation_.tick();
        }
        float main=renderVoice(0,dryMid,1.f,seamMix);
        if constexpr(Creative){
            motionAmount_.target=pos.active&&voiced?get(Param::motionMix)*.01f:0.f;
            const float m=motionAmount_.tick();
            const float moving=renderVoice(1,dryMid,m>.0001f?1.f:0.f);
            main=blend(main,moving,m);
        }
        if(advanced_&&!UnifiedSeam){
            const float guard=transient_.process(dryMid);
            formant_.analyse(dryMid,voiced,formantRatio_);
            main=formant_.process(main,voiced);
            main=blend(dryMid,main,guard);
        }
        Stereo wet{main+drySide,main-drySide};
        if constexpr(Creative){
        const unsigned duetDelay=latency_+static_cast<unsigned>(rate_*.006);
        const float duetDry=time_>=duetDelay?mid_[(wi+capacity-duetDelay)&mask]:0.f;
        const float duet=renderVoice(2,duetDry,f[2]>.0001f?1.f:0.f);
        const float backing=f[2]*.24f,width=y(2)*.01f;
        wet={main+drySide+backing*duet*(1.f+.35f*width),main-drySide+backing*duet*(1.f-.35f*width)};
        wet=fx_.breath(wet,f[1]*x(1)*.01f);
        if(topology_!=pendingTopology_){
            topologyFade_=std::max(0.f,topologyFade_-topologyStep_);
            if(topologyFade_<=0.f)topology_=pendingTopology_;
        }else topologyFade_=std::min(1.f,topologyFade_+topologyStep_);
        const auto beforeRack=wet;
        const auto order=decodeOrder(topology_);
        std::array<float,4> mixes{};
        for(unsigned n=0;n<4;++n)mixes[n]=slotMix_[n].tick()*f[n+3]*(fxPresent(topology_,n)?1.f:0.f);
        for(auto n:order){
            switch(n){
                case 0:wet=fx_.tube(wet,x(3)*.01f,mixes[n]);break;
                case 1:wet=fx_.compress(wet,x(4)*.01f,mixes[n]);break;
                case 2:wet=fx_.echo(wet,x(5),y(5)*.01f,mixes[n]);break;
                case 3:wet=fx_.mutate(wet,x(6),y(6)*.01f,mixes[n]);break;
                default:break;
            }
        }
        wet=blend(beforeRack,wet,topologyFade_);
        }
        Stereo out;
        if constexpr(UnifiedSeam){const float delta=main-dryMid;out={dry.l+delta,dry.r+delta};}
        else out=blend(dry,wet,wet_.tick());
        const float gain=gain_.tick();
        out={finiteSample(out.l*gain),finiteSample(out.r*gain)};
        telemetry_.inputPeak=std::max(std::max(std::abs(l),std::abs(r)),telemetry_.inputPeak*.9995f);
        telemetry_.outputPeak=std::max(std::max(std::abs(out.l),std::abs(out.r)),telemetry_.outputPeak*.9995f);
        ++time_;return out;
    }
    double rate_=48000;unsigned latency_=0,controlPeriod_=48,controlCount_=0;
    std::uint64_t time_=0,revision_=0;bool prepared_=false,wasVoiced_=false,learning_=false,pendingMidi_=false;
    unsigned noteAge_=0,noteMask_=0xfff,topology_=0,pendingTopology_=0;
    int targetNote_=-1;float alpha_=0,topologyStep_=0,topologyFade_=1,period_=0,correction_=0;
    Snapshot params_{};Telemetry telemetry_{};
    std::array<float,12> histogram_{};
    std::array<float,capacity> mid_{},leftHistory_{},rightHistory_{};
    bool advanced_=false,naturalTransitionSmoothing_=false,naturalPeriodicCentreCorrection_=false;float formantRatio_=1.f;
    std::conditional_t<LazyFormant,LazyFormantEnvelope,FormantEnvelope> formant_;VocalContour contour_;TransientGuard transient_;
    struct NoArticulation{};
    [[no_unique_address]] std::conditional_t<Articulation,ArticulationGuard,NoArticulation> articulation_;
    PitchTracker tracker_;Shifter shifter_;
    std::conditional_t<Creative,MotionClock,NoCreativeMotion> motion_;
    std::conditional_t<Creative,CreativeFx,NoCreativeRack> fx_;
    std::array<std::conditional_t<UnifiedSeam,UnifiedVoiceContinuity,std::conditional_t<CoherentSeam,CoherentVoiceContinuity,VoiceContinuity>>,voiceCount> seams_{};
    std::array<Smooth,Creative?7:0> fxMix_{};std::array<Smooth,Creative?4:0> slotMix_{};
    std::array<Smooth,Creative?14:0> axes_{};
    std::array<VoicePlan,voiceCount> plans_{};
    std::array<Drain,voiceCount> drains_{};
    std::array<VoiceEnergy,voiceCount> energy_{};
    float heldMotion_=0;
    std::conditional_t<Transitions,TransitionNoteDecision,std::conditional_t<PhraseAware,PhraseNoteDecision,NoteDecision>> noteDecision_;
    float glideAnchor_=0;bool glideHolding_=false;
    struct NoTimedIntent{void reset()noexcept{}};
    [[no_unique_address]] std::conditional_t<TimedIntent,TimedNoteIntent,NoTimedIntent> timedIntent_;
    float timedGlide_=0,cachedHz_=0,cachedMidi_=0;
    unsigned unvoicedTicks_=0;
    LeadActivity leadActivity_;bool leadActive_=false,periodConflict_=false;
    Smooth wet_,gain_,motionAmount_;
};
using Engine=EngineCore<true>; // Compatibility product: existing ID and state.
using FocusedEngine=EngineCore<false>; // Offline M6A candidate; no production admission yet.
using MusicalFocusedEngine=EngineCore<false,true>; // M6B ablation only; not the production engine.
using TransitionFocusedEngine=EngineCore<false,true,true,false>;
using ExpressiveFocusedEngine=EngineCore<false,true,true,true>; // M6C seam ablation; offline only.
using HighRegisterFocusedEngine=EngineCore<false,true,true,true,true>; // Frozen v0.6.0 reference.
using TimedFocusedEngine=EngineCore<false,true,true,true,true,true,false>;
using M7AFocusedEngine=EngineCore<false,true,true,true,true,true,true>; // Frozen M7A reference.
using ArticulationFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,false>;
using ArticulationLazyFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true>; // M7B ablation.
using M7BFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true>; // Selected natural fidelity product.
using HarmonicFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,true,false,false>;
using EpochFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,false,true,false>;
using HarmonicEpochFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,true,true,false>;
using AccuracyBaselineFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,true,true,true>; // Frozen M7B.9 reference.
using CentredAccuracyFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,true,true,true,true>; // Frozen centred evidence.
using SpectralAccuracyFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,true,true,true,true,true,false>;
using PhaseAccuracyFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,true,true,true,true,false,true>;
using HarmonicResolvedFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,true,true,true,true,true,true>; // Frozen M7B.9 reference.
using CompactAccuracyFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,true,true,true,true,true,true,true>; // Rejected corpus ablation.
using ContinuousAccuracyFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,true,true,true,true,true,true,false,true>; // Frozen continuous-render candidate.
using OverlapAccuracyFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,true,true,true,true,true,true,false,true,true>; // Rejected overlap-only ablation.
using CentreAccuracyFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,true,true,true,true,true,true,false,true,false,true>; // Frozen grain-centre candidate.
using AccuracyFocusedEngine=EngineCore<false,true,true,true,true,true,true,true,true,true,true,true,true,true,true,true,false,true,false,true,true>; // Phase-matched near-unity local tap.
}
