// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyMeter.h"
#include <atomic>
#include <cassert>
#include <limits>

using arsonmix::harmony_v2::HarmonyMeter;
int main()
{
    static_assert(std::atomic<HarmonyMeter::Frame>::is_always_lock_free);
    HarmonyMeter meter;
    for (double rate : {32000.,44100.,48000.,96000.,192000.}) {
        meter.prepare(rate);
        const auto n = static_cast<unsigned>(std::lround(rate*.01));
        for (unsigned i=0;i<n;++i) {
            meter.observe(0,-.25f);
            meter.observe(1,.5f);
            meter.observe(2,2.f);
            meter.observe(3,std::numeric_limits<float>::quiet_NaN());
            meter.finishSample();
            if (i+1<n) assert(meter.frame()==0);
        }
        const auto f=meter.frame();
        assert(std::abs(HarmonyMeter::level(f,0)-.25f)<.00002f);
        assert(std::abs(HarmonyMeter::level(f,1)-.5f)<.00002f);
        assert(HarmonyMeter::level(f,2)==1.f);
        assert(HarmonyMeter::level(f,3)==0.f);
        for (unsigned i=0;i<n;++i) meter.finishSample();
        assert(meter.frame()==0);
        meter.observe(0,1.f);
        meter.prepare(rate);
        for (unsigned i=0;i<n;++i) meter.finishSample();
        assert(meter.frame()==0);
    }
}
