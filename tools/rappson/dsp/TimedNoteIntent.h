// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MusicalNote.h"
#include <algorithm>
#include <cmath>
namespace rappson::dsp {
// Source-time evidence, not callback/control tick counts. Repeated or
// out-of-order observations cannot create a new musical decision.
class TimedNoteIntent final {
public:
    void reset() noexcept {note_=-1;lastAt_=-1.;centre_=previous_=origin_=slope_=0;pending_=-1;pendingAt_=motionAt_=0;direction_=0;glide_=false;initialized_=false;observations_=0;anchor_=0;resetOrnament(0);}
    void interrupt() noexcept {pending_=-1;direction_=0;glide_=false;initialized_=false;slope_=0;resetOrnament(0);}
    int update(double at,float midi,unsigned mask,float confidence,float humanize,bool preserveOrnaments=false) noexcept {
        const bool allowed=note_>=0&&(mask&(1u<<static_cast<unsigned>((note_%12+12)%12)));
        if(at<=lastAt_){if(!allowed){note_=nearestNote(midi,mask);pending_=-1;}return note_;}
        const int proposed=nearestNote(midi,mask);
        const float dt=initialized_?static_cast<float>(at-lastAt_):0.f;
        lastAt_=at;++observations_;
        if(!initialized_||dt>.022f){
            centre_=previous_=origin_=midi;slope_=0;direction_=0;glide_=false;pending_=-1;initialized_=true;motionAt_=at;resetOrnament(midi);
        }else{
            const float before=centre_,prev=previous_;
            const float delta=midi-previous_;previous_=midi;
            if(preserveOrnaments&&humanize>=.75f)observeOrnament(at,dt,midi,prev,delta,confidence);
            else resetOrnament(midi);
            centre_+=std::min(1.f,dt/.055f)*(midi-centre_);
            // Actual elapsed source time, not repeated zero derivatives.
            if(confidence<.90f||std::abs(delta)>std::max(.30f,60.f*dt)){
                slope_=0;direction_=0;glide_=false;origin_=midi;motionAt_=at;
            }else{
                slope_+=std::min(1.f,dt/.010f)*(delta/dt-slope_);
                const int sign=slope_>10.f?1:slope_<-10.f?-1:0;
                if(sign!=0&&sign!=direction_){direction_=sign;origin_=prev;motionAt_=at-dt;glide_=false;anchor_=note_>=0?static_cast<float>(note_)-before:0.f;}
                if(sign!=0&&at-motionAt_>=.014&&std::abs(midi-origin_)>=.85f&&(midi-origin_)*sign>0)glide_=true;
                if(std::abs(slope_)<5.f){direction_=0;origin_=midi;motionAt_=at;glide_=false;}
            }
        }
        if(humanize<.30f)glide_=false;
        if(!allowed){note_=proposed;centre_=midi;pending_=-1;return note_;}
        if(preserveOrnaments&&humanize>=.75f&&at<periodicUntil_){
            // A periodic excursion is not a new note. Keep the confirmed
            // note while its slow center agrees, but admit sustained center
            // motion; neither vibrato nor a previous note can lock forever.
            glide_=false;
            const int centered=nearestNote(periodicCentre_,mask);
            if(centered==note_||std::abs(periodicCentre_-note_)-std::abs(periodicCentre_-centered)<=.30f){
                pending_=-1;return note_;
            }
            if(pending_!=centered){pending_=centered;pendingAt_=at;return note_;}
            if(at-pendingAt_>=.080-1.e-9)return accept(centered,midi);
            return note_;
        }
        if(proposed==note_){pending_=-1;return note_;}
        const float advantage=std::abs(midi-note_)-std::abs(midi-proposed);
        if(humanize<.30f){if(advantage>=.65f&&confidence>=.90f)return accept(proposed,midi);if(advantage<=.18f){pending_=-1;return note_;}}
        else {
            if(std::abs(midi-note_)>=1.5f&&confidence>=.90f)return accept(proposed,midi);
            const bool landing=confidence>=.90f&&std::abs(midi-proposed)<=.24f&&std::abs(slope_)<18.f;
            const float amount=std::clamp((humanize-.30f)/.40f,0.f,1.f);
            const float intent=midi+amount*(centre_-midi);
            if(!landing&&(nearestNote(intent,mask)!=proposed||std::abs(intent-note_)-std::abs(intent-proposed)<=.18f)){pending_=-1;return note_;}
        }
        if(pending_!=proposed){pending_=proposed;pendingAt_=at;return note_;}
        // At least two distinct source observations, and actual elapsed dwell.
        if(at-pendingAt_>=(humanize<.30f?.006:.008)-1.e-9)return accept(proposed,midi);
        return note_;
    }
    bool gliding()const noexcept{return glide_;}
    float glideAnchor()const noexcept{return anchor_;}
    // Confirmed periodic excursion is expressive AC, not an independent tuning target.
    bool stableOrnamentCentre(float& centre) const noexcept {
        if(!initialized_||lastAt_>=periodicUntil_||pending_!=-1||note_<0||
           std::abs(periodicCentre_-static_cast<float>(note_))>.50f)return false;
        centre=periodicCentre_;return true;
    }
    unsigned observations()const noexcept{return observations_;}
private:
    void resetOrnament(float midi)noexcept{
        periodicCentre_=lastHalfCentre_=midi;turnPitch_=midi;flatAge_=0;turnAt_=lastAt_;
        half_=0;halfCount_=0;ornamentDirection_=0;periodicUntil_=0;
    }
    void observeOrnament(double at,float dt,float midi,float previous,float delta,float confidence)noexcept{
        if(confidence<.88f||std::abs(delta)>.50f){resetOrnament(midi);return;}
        const float velocity=delta/dt;
        flatAge_=std::abs(velocity)<=2.4f?flatAge_+dt:0.f;
        // A genuine held landing (e.g. a quick three-note ornament) ends
        // periodic authority. Vibrato extrema alone are only brief turns.
        if(flatAge_>=.030f){resetOrnament(midi);return;}
        const int sign=velocity>1.5f?1:velocity<-1.5f?-1:0;
        if(sign==0||sign==ornamentDirection_)return;
        if(ornamentDirection_){
            const double elapsed=at-dt-turnAt_;
            const float excursion=std::abs(previous-turnPitch_);
            if(elapsed>=.035&&elapsed<=.220&&excursion>=.10f){
                const float center=.5f*(previous+turnPitch_);
                const bool coherent=half_>0&&elapsed>=half_*.55&&elapsed<=half_*1.8&&
                    std::abs(center-lastHalfCentre_)<=.35f;
                halfCount_=coherent?std::min(3u,halfCount_+1u):1u;
                half_=elapsed;lastHalfCentre_=center;
                if(!coherent)periodicUntil_=0;
                if(halfCount_>=2){
                    // Estimate the center from measured extrema, not a
                    // low-pass value oscillating around a semitone boundary.
                    periodicCentre_=at<periodicUntil_?.5f*(periodicCentre_+center):center;
                    periodicUntil_=at+.250;
                }
            }else{half_=0;halfCount_=0;}
        }
        ornamentDirection_=sign;turnPitch_=previous;turnAt_=at-dt;
    }
    int accept(int n,float midi)noexcept{note_=n;centre_=midi;pending_=-1;return n;}
    double lastAt_=-1.,pendingAt_=0.,motionAt_=0.;
    float centre_=0,previous_=0,origin_=0,slope_=0,anchor_=0;
    int note_=-1,pending_=-1,direction_=0;unsigned observations_=0;
    bool glide_=false,initialized_=false;
    float periodicCentre_=0,lastHalfCentre_=0,turnPitch_=0,flatAge_=0;
    double turnAt_=0,half_=0,periodicUntil_=0;
    unsigned halfCount_=0;int ornamentDirection_=0;
};
// Humanize preserves AC expressive modulation, never a DC pitch-centre error.
inline float centredCorrection(float target,float midi,float modulation)noexcept{return target-midi+modulation;}
}
