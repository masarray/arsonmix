// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../third_party/arsonverb/include/arverb/Reverb.hpp"
#include <array>
namespace armix::builtin_fx {
inline constexpr int reverbSisPresetCount=20;
inline constexpr int reverbSisCustomItem=reverbSisPresetCount+1;
inline constexpr std::array<const char*,reverbSisPresetCount> vocalReverbPresetNames{{
    "Krenyess Vocal",
    "Sweet Karaoke",
    "Crisp Pop Plate",
    "Silky Ballad",
    "Tight Live Chamber",
    "Air Vocal Hall",
    "Warm Vintage Plate",
    "Large Stage Hall",
    "Acoustic Guitar Room",
    "Piano Concert Hall",
    "Drum Studio Room",
    "Keys Dream Hall",
    "Master Ceremony",
    "Album Ready Vocal",
    "Album Ready Ballad",
    "Album Ready Pop",
    "Live Vocal Focus",
    "Singer Comfort",
    "Live Ballad",
    "Angelic Vocal"
}};
struct ReverbSisFactoryProgram {int algorithm;std::array<float,arverb::parameterCount> values;int voicing;};
// Mix, predelay, decay, size, diffusion, damping, low cut, high cut,
// modulation depth/rate, width, early, duck. Stable IDs and names.
// Krenyess Vocal uses Post-Sum Silk (9); other forward vocal programs use Fresh Air (8).
// MC retains Coherent Silk (7), with a small speech ambience lift.
// Voice-first balance: reduce coherent early return and nominal singing Mix;
// keep delay, FDN, decay, air/damping, dynamics and saved settings intact.
// Saved
// states retain their actual stored values/profile. No automatic migration.
inline constexpr std::array<ReverbSisFactoryProgram,reverbSisPresetCount> reverbSisFactoryPrograms{{
    {1, {{0.2f,32.0f,2.2f,0.89f,0.94f,10400.0f,130.0f,15500.0f,0.12f,0.28f,1.08f,0.28f,0.28f}}, 9}, // Krenyess Vocal
    {1, {{0.21f,34.0f,1.85f,0.875f,0.9f,9800.0f,140.0f,14500.0f,0.09f,0.26f,1.06f,0.29f,0.28f}}, 8}, // Sweet Karaoke
    {1, {{0.17f,30.0f,1.5f,0.82f,0.92f,11000.0f,155.0f,14800.0f,0.07f,0.3f,1.06f,0.27f,0.3f}}, 8}, // Crisp Pop Plate
    {3, {{0.23f,48.0f,3.1f,1.4f,0.94f,7800.0f,145.0f,13500.0f,0.18f,0.28f,1.15f,0.22f,0.32f}}, 5}, // Silky Ballad
    {2, {{0.17f,12.0f,1.0f,0.75f,0.75f,7400.0f,135.0f,11500.0f,0.045f,0.22f,1.0f,0.36f,0.24f}}, 5}, // Tight Live Chamber
    {3, {{0.21f,44.0f,2.75f,1.32f,0.94f,9800.0f,135.0f,15500.0f,0.14f,0.27f,1.15f,0.22f,0.32f}}, 5}, // Air Vocal Hall
    {1, {{0.2f,34.0f,2.2f,0.92f,0.9f,5300.0f,130.0f,8500.0f,0.1f,0.25f,1.06f,0.27f,0.25f}}, 5}, // Warm Vintage Plate
    {3, {{0.24f,52.0f,3.65f,1.55f,0.93f,6900.0f,145.0f,11800.0f,0.18f,0.25f,1.17f,0.21f,0.32f}}, 5}, // Large Stage Hall
    {2, {{0.2f,14.0f,1.18f,0.83f,0.74f,6900.0f,110.0f,10500.0f,0.055f,0.23f,1.05f,0.48f,0.1f}}, 4}, // Acoustic Guitar Room
    {3, {{0.25f,25.0f,2.65f,1.35f,0.82f,5900.0f,95.0f,9800.0f,0.12f,0.2f,1.15f,0.38f,0.1f}}, 4}, // Piano Concert Hall
    {2, {{0.19f,8.0f,0.55f,0.7f,0.55f,6500.0f,100.0f,10300.0f,0.02f,0.16f,0.96f,0.66f,0.06f}}, 4}, // Drum Studio Room
    {3, {{0.27f,43.0f,4.4f,1.65f,0.9f,7000.0f,130.0f,12300.0f,0.28f,0.28f,1.2f,0.28f,0.12f}}, 4}, // Keys Dream Hall
    {2, {{0.115f,12.0f,0.38f,0.85f,0.90f,10500.0f,290.0f,14500.0f,0.015f,0.22f,0.72f,0.21f,0.65f}}, 7}, // Master Ceremony: close, speech-first ambience
    {1, {{0.19f,38.0f,2.35f,0.95f,0.94f,10000.0f,135.0f,15500.0f,0.11f,0.28f,1.1f,0.27f,0.32f}}, 8}, // Album Ready Vocal
    {3, {{0.21f,52.0f,3.1f,1.35f,0.94f,8800.0f,145.0f,14500.0f,0.16f,0.24f,1.16f,0.22f,0.32f}}, 5}, // Album Ready Ballad
    {1, {{0.2f,34.0f,1.75f,0.875f,0.92f,10800.0f,155.0f,15500.0f,0.08f,0.32f,1.07f,0.28f,0.3f}}, 8}, // Album Ready Pop
    {2, {{0.16f,20.f,.95f,.75f,.80f,8200.f,135.f,13500.f,.045f,.22f,.95f,0.34f,.65f}}, 5}, // Live Vocal Focus
    {1, {{0.2f,30.f,1.65f,.87f,.92f,9800.f,135.f,15000.f,.08f,.26f,1.05f,0.31f,.68f}}, 5}, // Singer Comfort
    {3, {{0.22f,42.f,2.60f,1.30f,.94f,8500.f,145.f,14500.f,.15f,.24f,1.15f,0.26f,.75f}}, 5}, // Live Ballad
    {1, {{0.23f,38.f,2.8f,1.05f,.94f,10500.f,155.f,15500.f,.15f,.27f,1.18f,0.22f,.25f}}, 8}, // Angelic Vocal candidate
}};
// Stable IDs: append new sounds; saved presets carry their actual parameters.
struct AlosisFactoryProgram {
    const char* name;
    ReverbSisFactoryProgram room;
    arverb::AlosisSculpt sculpt;
    bool karaoke=false;
};
inline constexpr arverb::AlosisSculpt alosisTone(
    float body, float air, float trim, float lowMidHz, float lowMidDb,
    float midHz, float midDb, float presenceDb = 0.f) noexcept
{
    arverb::AlosisSculpt tone;
    tone.values = {{body, air, trim,
        70.f, 0.f, .707f,
        lowMidHz, lowMidDb, .9f,
        midHz, midDb, 1.1f,
        2900.f, presenceDb, 1.25f,
        12000.f, 0.f, .707f}};
    return tone;
}
inline constexpr std::array<AlosisFactoryProgram,17> alosisFactoryPrograms{{
    // room: blend, predelay ms, tail s, size, diffusion, damping Hz, wet HP/LP,
    // mod depth ms, mod rate Hz, width, early, vocal focus (profile remains Alosis).
    {"Default", {1, {{.19f,46.f,1.80f,.87f,.94f,11800.f,260.f,16000.f,.11f,.28f,1.10f,.34f,.57f}}, 10},
        alosisTone(1.2f,2.3f,0.f,430.f,-2.8f,1450.f,-2.6f,-.8f)},
    {"Close Vocal", {2, {{.15f,21.f,.92f,.75f,.88f,10900.f,230.f,14700.f,.06f,.24f,.95f,.19f,.62f}}, 10}, {}},
    {"Air Plate", {1, {{.21f,36.f,2.08f,.97f,.95f,13300.f,205.f,17100.f,.13f,.30f,1.14f,.14f,.56f}}, 10}, {}},
    {"Silk Ballad", {3, {{.22f,54.f,2.68f,1.23f,.95f,9600.f,245.f,14200.f,.16f,.26f,1.15f,.13f,.67f}}, 10}, {}},
    {"K500 Golden Bloom", {1, {{.21f,75.f,2.88f,1.08f,.94f,11400.f,388.f,16000.f,.12f,.28f,1.14f,.12f,.64f}}, 10}, {}},
    {"Stage Air", {2, {{.16f,27.f,1.10f,.78f,.92f,12700.f,225.f,17000.f,.09f,.24f,.85f,.40f,.55f}}, 10},
        alosisTone(1.0f,2.1f,0.f,420.f,-3.0f,1380.f,-2.3f,-.8f)},
    {"Velvet Plate", {1, {{.20f,43.f,1.62f,.90f,.96f,11200.f,195.f,16100.f,.13f,.26f,1.05f,.32f,.61f}}, 10},
        alosisTone(2.5f,1.8f,-.3f,465.f,-3.3f,1510.f,-2.8f,-.7f)},
    {"Crisp Pop", {1, {{.18f,39.f,1.42f,.81f,.96f,14300.f,270.f,18000.f,.09f,.31f,.95f,.42f,.62f}}, 10},
        alosisTone(1.25f,3.3f,-.3f,480.f,-3.2f,1520.f,-3.0f,-.9f)},
    {"Warm Chamber", {2, {{.17f,29.f,1.30f,.81f,.95f,11100.f,175.f,15700.f,.16f,.24f,.90f,.30f,.53f}}, 10},
        alosisTone(1.8f,1.4f,0.f,400.f,-3.4f,1290.f,-2.1f,-1.0f)},
    {"Silk Air", {3, {{.22f,58.f,2.35f,1.12f,.97f,13200.f,235.f,17600.f,.10f,.25f,1.13f,.34f,.71f}}, 10},
        alosisTone(1.8f,3.f,-.4f,440.f,-3.2f,1490.f,-2.7f,-1.3f)},
    {"K500 Air Bloom", {1, {{.21f,75.f,2.88f,1.08f,.94f,12600.f,388.f,16000.f,.12f,.28f,1.14f,.38f,.64f}}, 10},
        alosisTone(1.5f,3.2f,-.3f,510.f,-3.0f,1480.f,-3.2f,-.9f)},
    {"Open Hall", {3, {{.22f,66.f,3.10f,1.24f,.97f,13600.f,295.f,17900.f,.08f,.26f,1.20f,.40f,.78f}}, 10},
        alosisTone(2.0f,2.9f,-.5f,510.f,-3.4f,1600.f,-3.0f,-1.4f)},
    // Forward audition choices: intentionally more return than the working presets.
    {"Velvet Lift", {1, {{.32f,47.f,1.92f,.95f,.96f,12300.f,205.f,16400.f,.13f,.26f,1.05f,.37f,.64f}}, 10},
        alosisTone(1.9f,3.8f,2.7f,460.f,-3.6f,1480.f,-3.4f,-.9f)},
    {"Neon Plate", {1, {{.31f,46.f,1.70f,.92f,.97f,14800.f,255.f,18300.f,.10f,.30f,1.07f,.47f,.68f}}, 10},
        alosisTone(2.4f,5.2f,.85f,480.f,-3.6f,1520.f,-3.5f,-1.4f)},
    {"K500 Spotlight", {1, {{.30f,75.f,2.88f,1.08f,.95f,13500.f,388.f,16000.f,.12f,.28f,1.14f,.48f,.69f}}, 10},
        alosisTone(2.7f,4.7f,-.45f,510.f,-3.5f,1480.f,-3.8f,-1.2f)},
    {"Sparkling Vocal", {1, {{.31f,43.f,2.08f,1.01f,.89f,13900.f,240.f,17600.f,.08f,.26f,1.16f,.21f,.65f}}, 10},
        alosisTone(1.9f,2.6f,.4f,475.f,-3.3f,1460.f,-3.2f,-1.1f)},
    {"Karaoke", {1, {{.27f,44.f,2.f,1.01f,.93f,12200.f,240.f,16400.f,.07f,.26f,1.04f,.18f,.55f}}, 10},
        alosisTone(1.6f,2.6f,-.3f,470.f,-3.1f,1470.f,-3.0f,-1.0f), true}
}};
} // namespace armix::builtin_fx
