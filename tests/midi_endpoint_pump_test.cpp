// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/midi/MidiEndpointPump.h"
#include <cassert>
#include <iostream>
using namespace armix::midi;
struct Port {
    Target fader{1,10,Param::fader},mute{1,10,Param::mute};
    Accepted a{.5,1},b{0,1};
    unsigned writes=0;
    Accepted* find(Target t){return t==fader?&a:t==mute?&b:nullptr;}
    std::optional<Accepted> read(Target t){auto* x=find(t);return x?std::optional<Accepted>{*x}:std::nullopt;}
    std::optional<Accepted> apply(ControlWrite w){auto* x=find(w.target);if(!x||w.expectedRevision!=x->revision)return {};
        ++writes;x->value=w.value;++x->revision;return *x;}
};
static bool cc(EndpointInbox& p,uint8_t v){const uint8_t data[]{0xb0,7,v};return p.capture(data,3);}
static bool note(EndpointInbox& p,uint8_t v){const uint8_t data[]{0x90,48,v};return p.capture(data,3);}
int main(){
    LearnCoordinator c;Registry r;Port p;
    assert(r.upsert({1,{1,0,7,Family::cc},p.fader})==Edit::ok);
    assert(r.upsert({2,{2,0,48,Family::note},p.mute})==Edit::ok);
    assert(c.activate(1,1,0,r));EndpointPump pump(c);
    auto a=std::make_shared<EndpointInbox>(1,1),b=std::make_shared<EndpointInbox>(2,2);
    assert(pump.attach(a)&&pump.attach(b)&&pump.active());
    assert(!pump.attach(a)); // stale generation cannot replace live port
    const uint8_t clock[]{0xf8};assert(!a->capture(clock,1)&&a->watermark()==0);
    assert(cc(*a,63)&&cc(*a,64)&&note(*b,0)&&note(*b,127));
    auto d=pump.drain(1,1,p,4,std::chrono::milliseconds(100));
    assert(d.events==4&&d.fenced==0&&p.a.value==.5&&p.b.value==1);
    // Flood device A; device B cannot be starved by it.
    for(unsigned i=0;i<256;++i)assert(cc(*a,static_cast<uint8_t>(i%128)));
    assert(note(*b,0)&&note(*b,127));
    d=pump.drain(1,2,p,4,std::chrono::milliseconds(100));
    assert(d.events==4&&p.b.value==0);
    // Overflow poisons only A, never applies queued stale fader input.
    while(cc(*a,127)){}
    assert(a->poisoned()&&!a->ready());
    const auto prev=p.a.value;
    assert(note(*b,0)&&note(*b,127));
    d=pump.drain(1,3,p,256,std::chrono::milliseconds(100));
    assert(d.fenced==1&&p.a.value==prev&&p.b.value==1);
    assert(pump.active());
    auto again=std::make_shared<EndpointInbox>(1,3);
    assert(pump.attach(again)&&!pump.attach(a));
    assert(cc(*again,20));auto floors=pump.watermarks();
    assert(c.arm(p.fader,floors,1)); // queued pre-arm packet cannot be captured
    d=pump.drain(1,4,p,256,std::chrono::milliseconds(100));
    assert(d.events==1&&c.phase()==LearnPhase::armed);
    assert(cc(*again,30)&&cc(*again,40));
    pump.drain(1,5,p,256,std::chrono::milliseconds(100));
    assert(c.phase()==LearnPhase::pending&&c.ticket()&&p.a.value==prev);
    const auto t=*c.ticket();assert(c.complete(t,true)==CommitResult::applied);
    assert(pump.detach(1,3)&&!again->ready()&&!cc(*again,100));
    assert(pump.detach(2,2)&&!pump.active());
    // More than 16 distinct controllers over time must not exhaust slots.
    // Recycled slots still reject old globally allocated generations.
    for(uint64_t i=4;i<68;++i){
        auto next=std::make_shared<EndpointInbox>(100+i,i);
        assert(pump.attach(next));
        assert(pump.detach(next->binding(),next->generation()));
        auto stale=std::make_shared<EndpointInbox>(100+i,i);
        assert(!pump.attach(stale));
    }
    std::array<std::shared_ptr<EndpointInbox>,16> simultaneous;
    for(size_t i=0;i<simultaneous.size();++i){
        simultaneous[i]=std::make_shared<EndpointInbox>(1000+i,68+i);
        assert(pump.attach(simultaneous[i]));
    }
    assert(!pump.attach(std::make_shared<EndpointInbox>(2000,84)));
    assert(pump.detach(1000,68));
    assert(pump.attach(std::make_shared<EndpointInbox>(2000,85)));
    assert(c.receive({{1000,0,7,Family::cc},68,999,127},1,100,p)==LearnCoordinator::Result::ignored);
    std::cout<<"MIDI endpoint ingress, overflow and fair drain contracts PASS\n";
}
