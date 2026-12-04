// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyLiveRenderer.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <limits>
#include <vector>

using namespace arsonmix::harmony_v2;
constexpr double pi = 3.141592653589793;

static void tone(std::vector<float>& data,double rate,double hz)
{
    for (std::size_t i=0;i<data.size();++i) {
        const double t = double(i)/rate;
        data[i] = float(.23*std::sin(2*pi*hz*t) + .12*std::sin(4*pi*hz*t) + .05*std::sin(6*pi*hz*t));
    }
}

static double amplitude(const std::vector<float>& data,double rate,double hz)
{
    double re=0., im=0.;
    for (std::size_t i=data.size()/2;i<data.size();++i) {
        const double angle=2*pi*hz*i/rate;
        re += data[i]*std::cos(angle);
        im += data[i]*std::sin(angle);
    }
    return 4*std::hypot(re,im)/data.size();
}

int main()
{
    HarmonyLiveRenderer renderer;
    for (const double rate : {32000.,44100.,48000.,96000.,192000.}) {
        assert(renderer.prepare(rate,false));
        assert(renderer.latencySamples()==std::lround(.04*rate));
        assert(renderer.setControls(Controls{.voices=3,.mix=1.f}));
        std::vector<float> left(static_cast<std::size_t>(rate)),right;
        tone(left,rate,146.8324);
        right=left;
        auto splitLeft=left,splitRight=right;
        const auto start=std::chrono::steady_clock::now();
        renderer.process(left.data(),right.data(),static_cast<int>(left.size()));
        const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        const auto meter = renderer.meterFrame();
        for (std::size_t lane=0;lane<HarmonyMeter::lanes;++lane)
            assert(HarmonyMeter::level(meter,lane)>.001f);
        assert(std::abs(renderer.trackedHz()-146.8324f)<1.6f);
        for (const double target : {174.614,220.,116.541})
            assert(amplitude(left,rate,target)>.006);
        std::printf("%.0f Hz: tracking %.2f Hz, three rendered roles, %.2f ms per 1 s PCM\n",rate,renderer.trackedHz(),elapsed);
        assert(renderer.prepare(rate,false));
        assert(renderer.setControls(Controls{.voices=3,.mix=1.f}));
        for (int p=0;p<static_cast<int>(left.size());p+=73)
            renderer.process(splitLeft.data()+p,splitRight.data()+p,std::min(73,static_cast<int>(left.size())-p));
        assert(left==splitLeft && right==splitRight);
        assert(renderer.meterFrame()==meter);
        assert(renderer.setControls(Controls{.voices=0,.mix=1.f}));
        tone(left,rate,146.8324);
        right=left;
        renderer.process(left.data(),right.data(),static_cast<int>(left.size()));
        assert(HarmonyMeter::level(renderer.meterFrame(),0)>.001f);
        for (std::size_t lane=1;lane<HarmonyMeter::lanes;++lane)
            assert(HarmonyMeter::level(renderer.meterFrame(),lane)==0.f);
        std::fill(left.begin(),left.end(),0.f);
        std::fill(right.begin(),right.end(),0.f);
        renderer.process(left.data(),right.data(),static_cast<int>(left.size()));
        assert(renderer.trackedHz()==0.f);
        assert(renderer.meterFrame()==0);
        assert(std::abs(left.back())<1e-5f && std::abs(right.back())<1e-5f);
    }
    // Non-finite input must be identical to zero substitution, not poison
    // the recursive filter/detector or persist into subsequent callbacks.
    std::vector<float> clean(48000),dirty;
    tone(clean,48000.,146.8324);
    dirty=clean;
    clean[2000]=clean[15000]=0.f;
    dirty[2000]=std::numeric_limits<float>::quiet_NaN();
    dirty[15000]=std::numeric_limits<float>::infinity();
    auto cleanR=clean,dirtyR=dirty;
    assert(renderer.prepare(48000.,false));
    renderer.process(clean.data(),cleanR.data(),48000);
    assert(renderer.prepare(48000.,false));
    renderer.process(dirty.data(),dirtyR.data(),48000);
    assert(clean==dirty && cleanR==dirtyR);
    LivePitch detector;
    detector.prepare(48000.);
    std::mt19937 generator(123);
    std::uniform_real_distribution<float> noise(-.10f,.10f);
    for (int i=0;i<48000;i++) detector.push(noise(generator));
    assert(detector.hz()==0.f);
}
