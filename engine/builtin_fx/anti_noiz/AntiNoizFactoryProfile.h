// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
namespace armix::builtin_fx::anti_noiz {
// Ambient mic idle (14–18 s at 44.1 kHz), mono-averaged power only.
// Smoothed sqrt-Hann 256-point FFT bins, every fourth bin. No PCM/phase.
inline constexpr std::array<float,33> factoryRoomPower{{
    1.2940101e-02f, 7.6525535e-04f, 1.5563188e-04f, 5.8714598e-05f,
    4.7547797e-05f, 6.5855400e-05f, 3.0205850e-05f, 2.0897993e-05f,
    2.0180997e-05f, 3.9051282e-05f, 1.9557854e-05f, 2.2692417e-05f,
    1.1581791e-05f, 1.2132724e-05f, 8.6408624e-06f, 8.3287016e-06f,
    7.7210263e-06f, 8.1971019e-06f, 9.3002937e-06f, 1.0003194e-05f,
    6.2352673e-06f, 6.4343015e-06f, 5.9041754e-06f, 4.4565623e-06f,
    3.6928895e-06f, 3.2337420e-06f, 2.9505134e-06f, 2.5567254e-06f,
    2.3721280e-06f, 1.9814216e-06f, 1.2732595e-06f, 3.9377547e-07f,
    8.3745916e-08f,
}};
inline float factoryPower(int bin,double rate,int n) noexcept {
    const double x=double(bin)*rate*64./(44100.*n);
    if(x>=32.)return 0.f; // no extrapolation beyond the recording
    const auto k=static_cast<std::size_t>(x);
    const auto v=factoryRoomPower[k]+float(x-k)*(factoryRoomPower[k+1]-factoryRoomPower[k]);
    // FFT white-noise power scales with window length (PSD × bin width × N²).
    // Calibrated threshold, not a measured level of the current microphone.
    return 5.0f*v*float(n)/256.f*float(rate/44100.);
}
}
