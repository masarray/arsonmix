// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../ParameterIds.h"
#include "MusicalNote.h"
#include <algorithm>
#include <cmath>
namespace rappson::dsp {
// Discrete correction target, separate from F0 estimator and GUI. A clearly
// different note is accepted immediately; ambiguous boundary excursions must
// persist. Unvoiced samples never acquire or synthesize a target.
class NoteDecision final {
public:
    void reset() noexcept {note_=-1;candidate_=-1;count_=0;}
    int update(float midi,int proposed,unsigned mask,float confidence,unsigned dwell) noexcept {
        const bool allowed=note_>=0&&(mask&(1u<<static_cast<unsigned>((note_%12+12)%12)));
        if(!allowed){note_=proposed;candidate_=-1;count_=0;return note_;}
        if(proposed==note_){candidate_=-1;count_=0;return note_;}
        const float advantage=std::abs(midi-note_)-std::abs(midi-proposed);
        if(advantage<=.18f){candidate_=-1;count_=0;return note_;}
        if(advantage>=.65f&&confidence>=.90f){note_=proposed;candidate_=-1;count_=0;return note_;}
        if(candidate_!=proposed){candidate_=proposed;count_=0;}
        if(++count_>=dwell){note_=proposed;candidate_=-1;count_=0;}
        return note_;
    }
    void interrupt() noexcept {candidate_=-1;count_=0;}
private:
    int note_=-1,candidate_=-1;unsigned count_=0;
};
// Causal phrase-intent candidate for the focused advanced engine only.
// Raw F0 remains the correction input; a slower note centre is used solely
// for discrete note selection. Large or sustained centred changes remain fast.
class PhraseNoteDecision final {
public:
    void prepare(double controlRate) noexcept {
        centreA_=static_cast<float>(1.-std::exp(-1./(controlRate*.055)));
        nearTicks_=std::max(1u,static_cast<unsigned>(std::lround(controlRate*.012)));
        reset();
    }
    void reset() noexcept {decision_.reset();centre_=0;note_=near_=-1;nearCount_=0;initialized_=false;}
    void interrupt() noexcept {decision_.interrupt();near_=-1;nearCount_=0;}
    int update(float midi,int proposed,unsigned mask,float confidence,unsigned dwell,float humanize) noexcept {
        if(!initialized_){centre_=midi;initialized_=true;}
        centre_+=centreA_*(midi-centre_);
        const bool allowed=note_>=0&&(mask&(1u<<static_cast<unsigned>((note_%12+12)%12)));
        if(humanize<.30f||!allowed){
            centre_=midi;near_=-1;nearCount_=0;
            return note_=decision_.update(midi,proposed,mask,confidence,dwell);
        }
        if(proposed!=note_&&confidence>=.90f&&std::abs(midi-proposed)<=.16f){
            if(near_!=proposed){near_=proposed;nearCount_=0;}
            ++nearCount_;
        }else{near_=-1;nearCount_=0;}
        if(confidence>=.90f&&proposed!=note_&&
           (std::abs(midi-note_)>=1.5f||nearCount_>=nearTicks_)){
            centre_=midi;
            return note_=decision_.update(midi,proposed,mask,confidence,dwell);
        }
        // Blend the centre towards raw F0 at intermediate Humanize values.
        const float amount=std::clamp((humanize-.30f)/.40f,0.f,1.f);
        const float intent=midi+amount*(centre_-midi);
        return note_=decision_.update(intent,nearestNote(intent,mask),mask,confidence,dwell);
    }
private:
    NoteDecision decision_;float centre_=0,centreA_=0;int note_=-1,near_=-1;
    unsigned nearCount_=0,nearTicks_=12;bool initialized_=false;
};
// Near-unity clock admission. Never run an inaudible independent synthesis
// clock indefinitely: its phase can drift from the fixed-delay dry source.
// Small hysteresis plus dwell eliminates rapid stop/start near zero; the
// existing supported grain seam handles all fades, without a second blend.
class LeadActivity final {
public:
    void reset() noexcept {active_=false;quiet_=0;}
    bool update(float semitones,float resonance,bool voiced) noexcept {
        if(!voiced){reset();return false;}
        const float cents=100.f*std::abs(semitones);
        const bool colored=std::abs(resonance-1.f)>=.002f;
        if(colored||cents>=2.f){active_=true;quiet_=0;}
        else if(active_&&cents<=.5f){
            if(++quiet_>=8u)reset();
        }else quiet_=0;
        return active_;
    }
private:
    bool active_=false;unsigned quiet_=0;
};
// UI-only debouncer, clocked by distinct meter publications (30Hz).
// First acquisition is immediate; a changed pitch class or loss of voicing
// takes two consecutive observations. Inactive transport clears immediately.
class DisplayNote final {
public:
    int update(int observed,bool active) noexcept {
        if(!active){current_=pending_=-1;count_=0;return current_;}
        if(observed==current_){pending_=observed;count_=0;return current_;}
        if(current_<0&&observed>=0){current_=pending_=observed;count_=0;return current_;}
        if(observed!=pending_){pending_=observed;count_=0;}
        if(++count_>=2){current_=pending_;count_=0;}
        return current_;
    }
private:
    int current_=-1,pending_=-1;unsigned count_=0;
};
}
