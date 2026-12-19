// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/device/AssistantContextCadence.h"
#include "../src/native_mixer/AssistantVocalGuide.h"
#include <cassert>
using armix::device::AssistantContextCadence;
int main(){
    using namespace armix::native_mixer;
    assert(isGuidedVocalEffect(GuidedVocalFx::enhancer,"armix.builtin.enhancer.v1"));
    assert(isGuidedVocalEffect(GuidedVocalFx::limiter,"armix.builtin.limiter.v1"));
    assert(!isGuidedVocalEffect(GuidedVocalFx::enhancer,"armix.builtin.limiter.v1"));
    GuidedMicSignal mic;
    for(unsigned i=1;i<12;++i)assert(!mic.observe(i*100,i,-60.f)); // no signal
    for(unsigned i=12;i<22;++i)assert(!mic.observe(i*100,i,-30.f)); // steady floor
    assert(!mic.observe(2210,21,-22.f)); // same producer sample cannot count
    assert(mic.observe(2250,22,-23.f));   // new sample, audible change on acknowledged route
    GuidedMicSignal pause;
    assert(!pause.observe(100,1,-30.f)&&!pause.observe(200,2,-10.f));
    assert(!pause.observe(2100,3,-24.f)); // stale history cannot confirm
    assert(isGuidedVocalEffect(GuidedVocalFx::reverb,"armix.builtin.alosis-reverb.v2"));
    assert(!isGuidedVocalEffect(GuidedVocalFx::done,"armix.builtin.alosis-reverb.v2"));
    armix::device::AssistantConversationPacing conversation;
    assert(!conversation.eligible(100,true)); // quiet window begins
    assert(!conversation.eligible(6099,true)&&conversation.eligible(6100,true));
    conversation.spoke(6100);
    assert(!conversation.eligible(6150,true)); // another suggestion cannot jump the queue
    assert(!conversation.eligible(24099,true)&&conversation.eligible(24100,true));
    assert(!conversation.eligible(24200,false)); // modal/foreground interruption
    assert(!conversation.eligible(24300,true)&&!conversation.eligible(30299,true));
    assert(conversation.eligible(30300,true));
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
