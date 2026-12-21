// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "HarmonyScalePlan.h"

namespace arsonmix::harmony_v2 {

constexpr bool chordContains(int midi, int root, int quality, int seventh=0) noexcept
{
    if (midi < 0 || midi > 127 || root < 0 || root > 11 || quality < 0 || quality > 1)
        return false;
    const int pitch = (midi % 12 - root + 12) % 12;
    return pitch == 0 || pitch == (quality == 0 ? 4 : 3) || pitch == 7 || ((seventh==10||seventh==11)&&pitch==seventh);
}

// Chord-aware upper, higher and lower harmony notes; the observed lead
// anchor is not moved. previousMidi is the last accepted nominal wet note per
// role (before pitch offset and expression); -1 means that role has no history.
// With no qualified chord, preserve the exact old diatonic plan.
inline std::optional<VoicePlan> planChordVoices(
    int anchor, int key, Scale scale, int chordRoot, int chordQuality,
    const std::array<int,3>& previousMidi = {-1,-1,-1}, unsigned voiceCount = 3, int seventh=0) noexcept
{
    const auto fallback = planVoices(anchor,key,scale);
    if (!fallback || chordRoot < 0 || chordRoot > 11 || chordQuality < 0 || chordQuality > 1)
        return fallback;

    // In ±12 semitones there are at most four chord classes per side.
    // A missing-note candidate keeps legal voices at extreme MIDI bounds
    // or when two requested upper roles would otherwise collide.
    std::array<std::array<int,5>,3> candidates{};
    std::array<std::array<int,5>,3> costs{},pitchClasses{};
    const int seventhClass=(seventh==10||seventh==11)?(chordRoot+seventh)%12:12;
    std::array<unsigned,3> sizes{};
    const auto distance=[](int a,int b) noexcept {return a<b?b-a:a-b;};
    constexpr std::array<int,3> nominalOffset{4,7,-4};
    for (unsigned role=0;role<3;++role) {
        sizes[role]=1;
        candidates[role][0]=pitchClasses[role][0]=-1;
        if (role>=voiceCount) continue;
        costs[role][0]=1200-static_cast<int>(role); // prefer the actual voice count
        const int direction=role==2?-1:1;
        const int nominal=fallback->targetMidi[role].value_or(anchor+nominalOffset[role]);
        const int previous=previousMidi[role];
        for (int interval=2;interval<=12;++interval) {
            const int midi=anchor+direction*interval;
            if (!chordContains(midi,chordRoot,chordQuality,seventh)) continue;
            const unsigned i=sizes[role]++;
            candidates[role][i]=midi;
            pitchClasses[role][i]=midi%12;
            costs[role][i]=4*distance(midi,nominal)
                +(previous>=0&&previous<=127?7*distance(midi,previous):0)
                +(interval==12?6:0); // exact lead octaves are a last resort
        }
    }

    // At most 5³ inexpensive combinations. Keep the two upper parts
    // ordered and distinct; prefer distinct chord classes where possible.
    VoicePlan result{anchor,{}};
    int bestCost=10000;
    for (unsigned a=0;a<sizes[0];++a)
        for (unsigned b=0;b<sizes[1];++b)
            for (unsigned c=0;c<sizes[2];++c) {
                const int upper=candidates[0][a],higher=candidates[1][b],lower=candidates[2][c];
                if (upper>=0&&higher>=0&&higher-upper<2) continue;
                const auto doubles=[](int x,int y) noexcept {return x>=0&&x==y?5:0;};
                const int up=pitchClasses[0][a],high=pitchClasses[1][b],low=pitchClasses[2][c];
                // Guide tone gets a small preference, not license to break
                // continuity, voice order, or the lead's actual register.
                const int colour=(up==seventhClass||high==seventhClass||low==seventhClass)?6:0;
                const int cost=costs[0][a]+costs[1][b]+costs[2][c]
                    +doubles(up,high)+doubles(up,low)+doubles(high,low)-colour;
                if (cost>=bestCost) continue;
                bestCost=cost;
                const auto note=[](int midi) noexcept -> std::optional<int> {
                    return midi>=0?std::optional<int>{midi}:std::nullopt;
                };
                result.targetMidi={note(upper),note(higher),note(lower)};
            }
    return result;
}
}
