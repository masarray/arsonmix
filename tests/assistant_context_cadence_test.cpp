// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/device/AssistantContextCadence.h"
#include "../src/native_mixer/AssistantVocalGuide.h"
#include "../src/native_mixer/AssistantKaraokeRecipe.h"
#include "../src/native_mixer/AssistantSpeechQueue.h"
#include <cassert>
using armix::device::AssistantContextCadence;
int main(){
    using namespace armix::native_mixer;
    using Source=GuidedVocalSource;
    using Fx=GuidedVocalFx;
    static_assert(guidedGoalVocalEffect(true,Source::mono,Fx::noise));
    static_assert(!guidedGoalVocalEffect(true,Source::stereo,Fx::noise));
    static_assert(guidedGoalVocalEffect(true,Source::unpatched,Fx::noise));
    static_assert(guidedGoalVocalEffect(true,Source::unpatched,Fx::compressor));
    static_assert(guidedGoalVocalEffect(true,Source::unpatched,Fx::reverb));
    static_assert(guidedGoalVocalEffect(true,Source::mono,Fx::delay));
    static_assert(guidedGoalVocalEffect(true,Source::stereo,Fx::delay));
    static_assert(guidedGoalVocalEffect(true,Source::unpatched,Fx::delay));
    static_assert(!guidedGoalVocalEffect(false,Source::mono,Fx::delay));
    static_assert(guidedGoalVocalEffect(true,Source::mono,Fx::enhancer));
    static_assert(guidedFxTarget(Fx::enhancer)==GuidedFxTarget::main);
    static_assert(guidedGoalVocalEffect(true,Source::mono,Fx::limiter));
    static_assert(guidedFxTarget(Fx::limiter)==GuidedFxTarget::main);
    assert(isGuidedVocalEffect(GuidedVocalFx::enhancer,"armix.builtin.enhancer.v1"));
    assert(isGuidedVocalEffect(GuidedVocalFx::limiter,"armix.builtin.limiter.v1"));
    assert(!isGuidedVocalEffect(GuidedVocalFx::enhancer,"armix.builtin.limiter.v1"));
    static_assert(guidedVocalCatalog.size()==static_cast<unsigned>(Fx::done));
    static_assert(guidedFxTarget(Fx::browserDucker)==GuidedFxTarget::browser);
    static_assert(!guidedManualVocalEffect(Fx::pitch)&&!guidedManualVocalEffect(Fx::enhancer));
    static_assert(!guidedGoalVocalEffect(false,Source::mono,Fx::browserDucker));
    assert(isGuidedVocalEffect(Fx::reverb,"armix.builtin.vocal-reverb.v1"));
    assert(!isGuidedVocalEffect(Fx::reverb,"armix.builtin.vocal-reverb.v1",true));
    assert(isGuidedVocalEffect(Fx::enhancer,"armix.builtin.enhancer.v2",true));
    const auto readId=[](const auto& bytes,unsigned offset){
        std::uint64_t v=0;for(unsigned i=0;i<8;++i)v|=std::uint64_t(bytes[offset+i])<<(8*i);return v;
    };
    unsigned count=0;
    for(unsigned i=0;i<static_cast<unsigned>(Fx::done);++i){
        const auto step=static_cast<Fx>(i);
        if(!guidedGoalVocalEffect(true,Source::mono,step))continue;
        auto state=assistant_recipe::localState(step,0x123456789abcdefULL,0xfedcba987654321ULL);
        assert(!state.empty());
        if(step==Fx::pitch)assert(readId(state,8)==0xfedcba987654321ULL);
        if(step==Fx::browserDucker)assert(readId(state,12)==0x123456789abcdefULL);
        ++count;
    }
    assert(count==13);
    assert(readId(assistant_recipe::pitchState,8)==0&&readId(assistant_recipe::browserDuckerState,12)==0);
    assert(readId(assistant_recipe::localState(Fx::pitch,55,0),8)==0);
    assert(assistant_recipe::localState(Fx::browserDucker,55,55).empty());
    AssistantSpeechQueue<int> speech;
    assert(speech.empty()&&!speech.pop(100));
    assert(speech.push(1,100)&&speech.push(2,200)&&speech.push(1,300));
    assert(speech.push(3,400)&&speech.push(4,500)&&!speech.push(5,600));
    for(int i=1;i<=4;++i)assert(speech.pop(1000)==i); // FIFO, no duplicate
    assert(speech.empty()&&speech.push(1,1000));
    assert(!speech.pop(31'000)); // no stale advice after a long-lived prompt
    assert(speech.push(2,0xfffffff0u)&&speech.pop(10)==2); // wrapping JUCE millisecond clock
    assert(speech.push(3,100));speech.clear();
    assert(!speech.pop(120)); // recovery/new goal invalidates old narration
    assert(speech.readTime(35)==5000&&speech.readTime(140)>5000&&speech.readTime(400)==10000);
    for(int i=1;i<=13;++i)assert(speech.push(i,100,90'000u,18));
    for(int i=1;i<=13;++i)assert(speech.pop(100+4000u*i)==i);
    assert(speech.empty()); // rapid DSP receipts stay ordered even when reading is slower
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
