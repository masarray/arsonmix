// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyVoiceCore.h"
#include "HarmonyBackingExpression.h"
#include "HarmonyChordPlan.h"
namespace arsonmix::harmony_v2 {
// Slew the absolute backing frequency, not the ratio: when lead F0
// jumps, ratio slew alone can overshoot the intended harmony note.
inline float stepHarmonyTargetHz(float previous,float desired,float low,float high,float alpha) noexcept {
    if(!(desired>0.f))return 0.f;
    if(!(previous>0.f))return std::clamp(desired,low,high);
    previous=std::clamp(previous,low,high);
    const float next=previous+alpha*(desired-previous);
    return std::abs(next-desired)<high*5.e-6f?desired:next;
}
// Audio-owned, causal musical state. Advance only on fresh detector frames.
class HarmonyMusicalGesture {
public:
    enum class Motion {unvoiced,steady,vibrato,glide};
    void reset() noexcept {*this={};}
    void observe(float hz,float confidence,float seconds=.0145f) noexcept {
        if(!std::isfinite(hz)||hz<65.f||hz>900.f||!std::isfinite(confidence)||confidence<.69f){
            clearPending();
            // One missed frame must not introduce a discontinuity in an
            // otherwise sustained vibrato. A second miss (or no F0) ends it.
            if(++misses_>=2||!(hz>0.f))reset();
            return;
        }
        misses_=0;
        const float n=69.f+12.f*std::log2(hz/440.f);
        if(anchor_<0){anchor_=int(std::lround(n));note_=n;motion_=Motion::steady;return;}
        const float step=n-note_;
        const int direction=step>.065f?1:step<-.065f?-1:0;
        if(direction){
            if(direction==direction_)run_=std::min(4,run_+1);
            else{if(direction_&&std::abs(n-anchor_)<.95f)reversal_=3;run_=1;}
            direction_=direction;
        }else run_=0;
        if(reversal_>0)--reversal_;
        motion_=run_>=2&&std::abs(n-anchor_)>.75f?Motion::glide:reversal_>0?Motion::vibrato:Motion::steady;
        const float distance=std::abs(n-anchor_);
        const int nearest=int(std::lround(n));
        if(nearest!=anchor_&&distance>.59f){
            const int interval=std::abs(nearest-anchor_);
            const bool confident=confidence>.84f;
            if(nearest!=pending_){
                pending_=nearest;
                votes_=1;
                stepped_=confident&&std::abs(step)>.49f&&std::abs(step-lastStep_)>.35f&&
                    std::abs(n-float(nearest))<.42f;
            }else ++votes_;
            // Beyond the supported vibrato range, require corroboration
            // but do not make a sung leap wait for pitch to become flat.
            const bool clearLeap=confident&&distance>1.45f;
            const bool sustainedLeap=confidence>.75f&&interval>=2&&votes_>=2;
            const bool settledStep=stepped_&&votes_>=2&&std::abs(step)<.29f;
            // Ambiguous adjacent contours need a persistent new center,
            // not consecutive low slopes at a wide vibrato crest.
            const bool clearCenter=confidence>.84f&&distance>1.01f&&votes_>=2;
            if(clearLeap||sustainedLeap||clearCenter||settledStep||votes_>=8){
                anchor_=nearest;
                backing_.reset();
                clearPending();
            }
        }else clearPending();
        note_=n;lastStep_=step;
        if(std::abs(step)>.68f)backing_.reset();
        else backing_.observe(n-float(anchor_),seconds);
    }
    int anchor() const noexcept {return anchor_;}
    Motion motion() const noexcept {return motion_;}
    float expression() const noexcept {
        if(anchor_<0)return 0.f;
        // No gain discontinuity when a vibrato crest is classified as
        // steady/glide for one detector frame. Bound wet-only intonation.
        return std::clamp((note_-float(anchor_))*.86f,-.82f,.82f);
    }
    void clearRegisters() noexcept {
        registers_.fill(-1000.f);octaves_.fill(99);baseMidi_.fill(-1);planAnchor_=-1;
    }
    Voicing plan(float hz,const PreparedControls& settings,double rate,int chordRoot=-1,int chordQuality=-1,int seventh=0) noexcept {
        if(anchor_<0||hz<65.f||hz>900.f||!std::isfinite(hz))return {};
        Voicing out;out.sourcePeriod=float(rate/hz);
        const auto count=std::min<std::size_t>(settings.values.voices,3);
        const bool guided=chordRoot>=0&&chordRoot<12&&(chordQuality==0||chordQuality==1);
        if(!guided){chordRoot=-1;chordQuality=-1;seventh=0;}
        if(planAnchor_!=anchor_||planKey_!=settings.values.key||planScale_!=settings.values.scale||
           planRoot_!=chordRoot||planQuality_!=chordQuality||planSeventh_!=seventh||planCount_!=count){
            const auto next=guided?
              planChordVoices(anchor_,settings.values.key,settings.values.scale,
                              chordRoot,chordQuality,baseMidi_,unsigned(count),seventh):
              planVoices(anchor_,settings.values.key,settings.values.scale);
            planNotes_=next.value_or(VoicePlan{});
            planAnchor_=anchor_;planKey_=settings.values.key;planScale_=settings.values.scale;
            planRoot_=chordRoot;planQuality_=chordQuality;planSeventh_=seventh;planCount_=count;
        }
        const float input=69.f+12.f*std::log2(hz/440.f);
        for(std::size_t i=0;i<3;++i){
            if(i>=count||!planNotes_.targetMidi[i]){registers_[i]=-1000.f;octaves_[i]=99;baseMidi_[i]=-1;continue;}
            const float written=float(*planNotes_.targetMidi[i])+settings.values.pitchSemitones;
            const float desired=written+backing_.contour(expression(),i);
            const float writtenInterval=written-float(anchor_);
            float chosen=0.f,best=10000.f;int chosenOctave=99;
            bool bestFlip=true;
            for(int octave=-2;octave<=2;++octave){
                const float target=desired+12.f*octave,interval=target-input;
                // A previous register may stay at the legal ratio boundary
                // through a tiny expressive excursion (max 15 cents). This
                // avoids an octave fold/unfold cycle at +/-12 semitones.
                const float bound=octave==octaves_[i]?12.15f:12.f;
                if(interval< -bound||interval>bound)continue;
                // Preserve role identity and minimize movement between legal
                // octave-equivalent registers; prefer nominal on first use.
                const float cost=registers_[i]>-999.f?std::abs(target-registers_[i])+.05f*std::abs(float(octave)):std::abs(float(octave));
                // Keep an upper backing part above (and a lower part below)
                // the lead where the written, transposed part calls for it.
                // Use the note centre, not the instantaneous vibrato, so
                // crossing a near-unison crest cannot switch registers.
                const float foldedInterval=writtenInterval+12.f*float(octave);
                const bool flip=(writtenInterval>.05f&&foldedInterval<-.05f)||
                                (writtenInterval<-.05f&&foldedInterval>.05f);
                // Lexicographic preference; an out-of-range same-side
                // part still uses a legal fold rather than falling silent.
                if(chosenOctave==99||(!flip&&bestFlip)||(flip==bestFlip&&cost<best)){
                    best=cost;bestFlip=flip;chosen=target;chosenOctave=octave;
                }
            }
            if(best<10000.f){registers_[i]=chosen;octaves_[i]=chosenOctave;
                baseMidi_[i]=*planNotes_.targetMidi[i]+12*chosenOctave;
                out.ratios[i]=std::clamp(std::exp2((chosen-input)/12.f),.5f,2.f);}
        }
        return out;
    }
private:
    void clearPending() noexcept {pending_=-1;votes_=0;stepped_=false;}
    int anchor_=-1,pending_=-1,votes_=0,misses_=0,direction_=0,run_=0,reversal_=0;
    bool stepped_=false;
    float note_=0.f,lastStep_=0.f;
    Motion motion_=Motion::unvoiced;
    HarmonyBackingExpression backing_{};
    std::array<float,3> registers_{-1000.f,-1000.f,-1000.f};
    std::array<int,3> octaves_{99,99,99},baseMidi_{-1,-1,-1};
    VoicePlan planNotes_{};
    int planAnchor_=-1,planKey_=-1,planRoot_=-1,planQuality_=-1,planSeventh_=0;
    Scale planScale_=Scale::major;
    std::size_t planCount_=0;
};
}
