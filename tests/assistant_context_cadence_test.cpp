// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/device/AssistantContextCadence.h"
#include <cassert>
using armix::device::AssistantContextCadence;
int main(){
    AssistantContextCadence p;
    assert(p.tick(100)&&!p.tick(199)&&p.tick(1100));
    for(unsigned i=1;i<=25;++i)assert(!p.observeQuiet(1000*i,i,-60.f));
    p.clearEvidence();
    for(unsigned i=26;i<38;++i)assert(!p.observeQuiet(1000*i,i,i%2?-34.f:-28.f));
    assert(p.observeQuiet(38000,38,-32.f));
    assert(!p.observeQuiet(39000,39,-17.f));
    p.clearEvidence();
    for(unsigned i=40;i<=60;++i)assert(!p.observeQuiet(1000*i,40,-31.f));
    p.clearEvidence();
    for(unsigned i=61;i<=82;++i)assert(!p.observeQuiet(1000*i,i,-32.f));
    assert(!p.observeQuiet(90000,83,-28.f));
}
