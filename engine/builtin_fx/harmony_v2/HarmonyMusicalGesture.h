// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyVoiceCore.h"
#include "HarmonyBackingExpression.h"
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
            backing_.reset();
            if(++misses_>=2||hz<=0.f)reset();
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
        if(nearest!=anchor_&&distance>.70f){
            // Passing the half-step boundary is not evidence of a new note.
            // Only a credible discontinuity or a settled arrival may
            // change the discrete harmony; the contour remains audible.
            if(nearest!=pending_){
                pending_=nearest;
                startSettling(n);
                stepped_=confidence>.84f&&std::abs(step)>.78f&&
                    std::abs(n-float(nearest))<.20f;
            }else if(std::abs(step)<.095f&&std::abs(n-float(nearest))<.24f){
                const float low=std::min(settlingLow_,n),high=std::max(settlingHigh_,n);
                if(high-low<=.13f){settlingLow_=low;settlingHigh_=high;++settled_;}
                else{startSettling(n);stepped_=false;}
            }else{startSettling(n);stepped_=false;}
            const bool clearLeap=confidence>.84f&&std::abs(step)>1.45f&&distance>1.45f;
            // Five frame intervals in a narrow band, not five adjacent
            // small deltas that could accumulate along a vibrato crest.
            // This adds no PCM lookahead. Use the fast path for a true
            // discrete jump; a bent entry needs evidence of a new center.
            if(clearLeap||settled_>=(stepped_?1:5)){
                anchor_=nearest;
                backing_.reset();
                clearPending();
            }
        }else clearPending();
        note_=n;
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
    void clearRegisters() noexcept {registers_.fill(-1000.f);octaves_.fill(99);}
    Voicing plan(float hz,const PreparedControls& settings,double rate) noexcept {
        if(anchor_<0||hz<65.f||hz>900.f||!std::isfinite(hz))return {};
        Voicing out;out.sourcePeriod=float(rate/hz);
        const auto notes=planVoices(anchor_,settings.values.key,settings.values.scale);
        if(!notes)return out;
        const float input=69.f+12.f*std::log2(hz/440.f);
        const auto count=std::min<std::size_t>(settings.values.voices,3);
        for(std::size_t i=0;i<3;++i){
            if(i>=count||!notes->targetMidi[i]){registers_[i]=-1000.f;octaves_[i]=99;continue;}
            const float desired=float(*notes->targetMidi[i])+settings.values.pitchSemitones+backing_.contour(expression(),i);
            float chosen=0.f,best=10000.f;int chosenOctave=99;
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
                if(cost<best){best=cost;chosen=target;chosenOctave=octave;}
            }
            if(best<10000.f){registers_[i]=chosen;octaves_[i]=chosenOctave;out.ratios[i]=std::clamp(std::exp2((chosen-input)/12.f),.5f,2.f);}
        }
        return out;
    }
private:
    void startSettling(float n) noexcept {settled_=0;settlingLow_=settlingHigh_=n;}
    void clearPending() noexcept {pending_=-1;settled_=0;stepped_=false;}
    int anchor_=-1,pending_=-1,settled_=0,misses_=0,direction_=0,run_=0,reversal_=0;
    bool stepped_=false;
    float note_=0.f,settlingLow_=0.f,settlingHigh_=0.f;
    Motion motion_=Motion::unvoiced;
    HarmonyBackingExpression backing_{};
    std::array<float,3> registers_{-1000.f,-1000.f,-1000.f};
    std::array<int,3> octaves_{99,99,99};
};
}
