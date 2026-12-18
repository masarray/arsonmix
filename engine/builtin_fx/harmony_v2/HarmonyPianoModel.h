// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyMeter.h"
#include "HarmonyVisualFormat.h"

namespace arsonmix::harmony_v2 {
// Display-only state. Never drives pitch correction, MIDI or the audio callback.
struct PianoNotes {
    static constexpr int keyCount=36, defaultFirst=48; // C3 to B5
    static constexpr float stemGate=.0022f;
    int first=defaultFirst;
    std::array<int,4> midi{{-1,-1,-1,-1}};
    bool operator==(const PianoNotes&) const noexcept = default;

    static constexpr bool isWhite(int semitone) noexcept {
        switch(semitone%12) {
            case 1: case 3: case 6: case 8: case 10:return false;
            default:return true;
        }
    }
    unsigned roles(int note) const noexcept {
        unsigned mask=0;
        for(std::size_t i=0;i<midi.size();++i)
            if(midi[i]>=0&&midi[i]==note)mask|=1u<<i;
        return mask;
    }
    static int stableNote(float hz,int old) noexcept {
        const auto next=displayMidi(hz);
        if(next<0||old<0||next==old)return next;
        const auto pitch=69.+12.*std::log2(double(hz)/440.);
        return std::abs(pitch-double(old))<=.62?old:next;
    }
    void update(HarmonyMeter::Frame stems,const std::array<float,3>& ratios,float hz,
                bool fresh,int voiceCount) noexcept {
        if(!fresh){*this=PianoNotes{};return;}
        if(!std::isfinite(hz)||hz<65.f||hz>900.f){midi.fill(-1);return;}
        for(std::size_t i=0;i<midi.size();++i) {
            const float r=i?ratios[i-1]:1.f;
            midi[i]=int(i)<=voiceCount&&HarmonyMeter::level(stems,i)>=stemGate&&r>=.5f&&r<=2.f
                ?stableNote(hz*r,midi[i]):-1;
        }
        int low=128,high=-1;
        for(const int value:midi)if(value>=0){low=std::min(low,value);high=std::max(high,value);}
        if(high<0)return;
        // Hold the octave window until a real note would fall outside it.
        // Re-anchor by whole octaves so the piano topology never shifts under vibrato.
        if(low<first||high>=first+keyCount)
            first=std::clamp((low/12)*12,0,84);
    }
};
}
