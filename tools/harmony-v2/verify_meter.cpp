// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyLiveRenderer.h"
#include <memory>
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
    // The Shift fallback keeps signal audible but must not light a
    // synthesized note. Real shifted PCM must still light the wet stem.
    using namespace arsonmix::harmony_v2;
    auto core=std::make_unique<HarmonyVoiceCore>();
    constexpr double rate=48000.;
    assert(core->prepare(rate,true));
    Controls controls; controls.mode=Mode::shift;controls.pitchSemitones=7.f;controls.mix=1.f;
    PreparedControls prepared;assert(core->prepareControls(controls,prepared));
    std::array<float,480> left{},right{};
    int frame=0;
    const auto run=[&](const Voicing& voice){
        for(int block=0;block<40;++block){
            for(std::size_t i=0;i<left.size();++i)
                left[i]=right[i]=.25f*std::sin(float(6.28318530718*220.*frame++/rate));
            core->process(left.data(),right.data(),left.size(),prepared,voice);
        }
        return core->meterFrame();
    };
    auto silentWet=run({});
    assert(HarmonyMeter::level(silentWet,0)>.20f&&HarmonyMeter::level(silentWet,1)==0.f);
    assert(std::any_of(left.begin(),left.end(),[](float v){return std::abs(v)>.1f;}));
    auto realWet=run(prepareVoicing(220.f,prepared,rate));
    assert(HarmonyMeter::level(realWet,1)>.02f);
}
