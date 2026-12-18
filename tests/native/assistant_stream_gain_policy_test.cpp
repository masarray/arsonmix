// SPDX-License-Identifier: AGPL-3.0-only
#include "../../src/native_mixer/AssistantStreamGainPolicy.h"
#include <cassert>
#include <limits>
using namespace armix::assistant;
int main() {
    const StreamGainTarget t{-16,-1};
    const StreamGainEvidence e{{1,2,3,4,5,6},true,true,true,21,-22,-5,1,0,-12,12};
    auto propose=[&](auto x){return suggestStreamGain(x,t);};
    assert(propose(e) && propose(e)->toDb==2 && stillApplies(*propose(e),e,t));
    auto x=e; x.verifiedStream=false;assert(!propose(x));
    x=e;x.measuredProgrammeSeconds=19;assert(!propose(x));
    x=e;x.peakGainReductionDb=2;assert(!propose(x));
    x=e;x.maxTruePeakDbtp=-1.2;assert(!propose(x));
    x=e;x.maxTruePeakDbtp=.1;assert(propose(x)->toDb<0);
    x=e;x.integratedLufs=-11;assert(propose(x)->toDb==-2);
    x=e;x.integratedLufs=-16.5;assert(!propose(x));
    x=e;x.integratedLufs=std::numeric_limits<double>::quiet_NaN();assert(!propose(x));
    x=e;x.key.settingsRevision++;assert(!stillApplies(*propose(e),x,t));
    x=e;x.key.measurementGeneration++;assert(!stillApplies(*propose(e),x,t));
    x=e;x.fresh=false;assert(!stillApplies(*propose(e),x,t));
    x=e;x.maxInputGainDb=.25;assert(!propose(x));
}
