// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
#include <optional>

namespace arsonmix::harmony_v2 {
enum class Scale { major, naturalMinor };

inline constexpr std::array<int,7> majorIntervals{0,2,4,5,7,9,11};
inline constexpr std::array<int,7> minorIntervals{0,2,3,5,7,8,10};
constexpr bool scaleContains(int pitchClass,int key,Scale scale) noexcept {
    if(pitchClass<0||pitchClass>11||key<0||key>11)return false;
    const int interval=(pitchClass-key+12)%12;
    for(int n:scale==Scale::major?majorIntervals:minorIntervals)if(n==interval)return true;
    return false;
}
struct VoicePlan {
    int anchorMidi;
    std::array<std::optional<int>, 3> targetMidi;
};

// Run when the stable detected note or scale changes. The dry stem stays untouched.
inline std::optional<VoicePlan> planVoices(int detectedMidi, int key, Scale scale) noexcept
{
    if (detectedMidi < 0 || detectedMidi > 127 || key < 0 || key > 11)
        return std::nullopt;

    const auto& intervals = scale == Scale::major ? majorIntervals : minorIntervals;
    const auto noteAtDegree = [&](int degree) {
        const int index = (degree % 7 + 7) % 7;
        const int octave = (degree - index) / 7;
        return key + octave * 12 + intervals[static_cast<std::size_t>(index)];
    };
    const int octaveBase = ((detectedMidi - key + 12) / 12 - 1) * 7;
    int anchor = octaveBase;
    int bestDistance = 128;
    for (int degree = octaveBase - 1; degree <= octaveBase + 7; ++degree) {
        const int note = noteAtDegree(degree);
        if (note < 0 || note > 127)
            continue;
        const int difference = note - detectedMidi;
        const int distance = difference < 0 ? -difference : difference;
        if (distance < bestDistance) {
            bestDistance = distance;
            anchor = degree;
        }
    }
    VoicePlan result{noteAtDegree(anchor), {}};
    constexpr std::array<int, 3> offsets{2, 4, -2};
    for (std::size_t voice = 0; voice < offsets.size(); ++voice) {
        const int note = noteAtDegree(anchor + offsets[voice]);
        if (note >= 0 && note <= 127)
            result.targetMidi[voice] = note;
    }
    return result;
}
}
