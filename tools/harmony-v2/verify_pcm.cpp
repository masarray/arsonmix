// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyVoiceCore.h"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace arsonmix::harmony_v2;
constexpr double pi = 3.141592653589793;

static double amplitude(const std::vector<float>& data, double rate, double hz)
{
    double re = 0., im = 0.;
    for (std::size_t i = data.size()/2; i < data.size(); ++i) {
        const double angle = 2.*pi*hz*i/rate;
        re += data[i]*std::cos(angle);
        im += data[i]*std::sin(angle);
    }
    return 4.*std::hypot(re,im)/data.size();
}

int main()
{
    HarmonyVoiceCore core;
    PreparedControls settings;
    assert(!core.prepare(0.));
    assert(core.prepare(48000.));
    assert(core.latencySamples() == 2400);
    assert(!core.prepareControls(Controls{.key=12},settings));
    assert(core.prepareControls(Controls{.mix=0.f},settings));
    std::vector<float> left(96000), right(left.size());
    left[0] = .5f;
    right[0] = -.25f;
    core.process(left.data(),right.data(),left.size(),settings,{});
    assert(left[2399] == 0.f && left[2400] == .5f && right[2400] == -.25f && left[2401] == 0.f);

    constexpr float source = 146.8324f;
    for (const auto scale : {Scale::naturalMinor, Scale::major}) {
        assert(core.prepare(48000.));
        assert(core.prepareControls(Controls{.scale=scale,.voices=1,.mix=1.f},settings));
        const auto voice = prepareVoicing(source,settings,48000.);
        assert(voice.ratios[0] > 1.f && voice.ratios[1] == 0.f);
        for (std::size_t i = 0; i < left.size(); ++i)
            left[i] = right[i] = .3f*static_cast<float>(std::sin(2.*pi*source*i/48000.));
        for (std::size_t offset = 0; offset < left.size(); offset += 63)
            core.process(left.data()+offset,right.data()+offset,
                         std::min<std::size_t>(63,left.size()-offset),settings,voice);
        const double hz = source*voice.ratios[0];
        const double atTarget = amplitude(left,48000.,hz);
        const double atDry = amplitude(left,48000.,source);
        std::printf("Rendered %.2f Hz: target %.5f, dry %.5f\n",hz,atTarget,atDry);
        assert(atTarget > .006 && atTarget > atDry*2);
        assert(amplitude(left,48000.,hz) > amplitude(right,48000.,hz));
        std::fill(left.begin(),left.end(),0.f);
        std::fill(right.begin(),right.end(),0.f);
        core.process(left.data(),right.data(),left.size(),settings,{});
        assert(std::abs(left.back())<1e-5f && std::abs(right.back())<1e-5f);
    }
    assert(core.prepare(48000.));
    assert(core.prepareControls(Controls{.voices=3,.mix=1.f},settings));
    const auto full = prepareVoicing(source,settings,48000.);
    assert(full.ratios[0] > 1.f && full.ratios[1] > full.ratios[0] && full.ratios[2] < 1.f);
    for (std::size_t i = 0; i < left.size(); ++i)
        left[i] = right[i] = .3f*static_cast<float>(std::sin(2.*pi*source*i/48000.));
    auto splitLeft = left, splitRight = right;
    core.process(left.data(),right.data(),left.size(),settings,full);
    for (const auto ratio : full.ratios)
        assert(amplitude(left,48000.,source*ratio) > .006);
    assert(core.prepare(48000.));
    for (std::size_t offset = 0; offset < left.size(); offset += 127)
        core.process(splitLeft.data()+offset,splitRight.data()+offset,
                     std::min<std::size_t>(127,left.size()-offset),settings,full);
    assert(left == splitLeft && right == splitRight);
    std::puts("Three PCM roles and exact block partition parity passed.");
    assert(core.prepare(192000.));
    assert(core.latencySamples()==9600);
}
