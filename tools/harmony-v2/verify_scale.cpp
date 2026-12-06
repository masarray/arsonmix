// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyScalePlan.h"
#include <cassert>
#include <cstdio>
int main()
{
    using namespace arsonmix::harmony_v2;
    const auto minor = planVoices(50, 2, Scale::naturalMinor);
    const auto major = planVoices(50, 2, Scale::major);
    assert(minor && minor->targetMidi[0] == 53 && minor->targetMidi[1] == 57 && minor->targetMidi[2] == 46);
    assert(major && major->targetMidi[0] == 54 && major->targetMidi[1] == 57 && major->targetMidi[2] == 47);
    assert(planVoices(51, 2, Scale::naturalMinor)->anchorMidi == 50);
    assert(!planVoices(-1, 2, Scale::major));
    assert(!planVoices(50, 12, Scale::major));
    int cases = 0;
    for (int key=0; key<12; ++key) for (auto scale : {Scale::major,Scale::naturalMinor}) {
        constexpr std::array<int,7> majorSteps{0,2,4,5,7,9,11}, minorSteps{0,2,3,5,7,8,10};
        const auto& steps = scale == Scale::major ? majorSteps : minorSteps;
        const auto inScale = [&](int n) {
            if (n<0 || n>127) return false;
            for (int step:steps) if ((n-key+12)%12==step) return true;
            return false;
        };
        for (int i=0;i<128;++i) {
            const auto plan=planVoices(i,key,scale);
            assert(plan && inScale(plan->anchorMidi));
            if (plan->targetMidi[0]) assert(*plan->targetMidi[0]>plan->anchorMidi);
            if (plan->targetMidi[1]) assert(*plan->targetMidi[1]>plan->anchorMidi);
            if (plan->targetMidi[2]) assert(*plan->targetMidi[2]<plan->anchorMidi);
            for (const auto note:plan->targetMidi) if (note) assert(inScale(*note));
            ++cases;
        }
    }
    std::printf("%d native scale cases passed\n",cases);
}
