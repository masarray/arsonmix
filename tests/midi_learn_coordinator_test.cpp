// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/midi/MidiLearnCoordinator.h"
#include <cassert>
#include <iostream>
using namespace armix::midi;
struct Port {
    Target fader{1,10,Param::fader},mute{1,10,Param::mute},pan{1,10,Param::pan};
    Accepted f{.25,1},m{0,1},p{.5,1};
    size_t writes=0;
    Accepted* get(Target t){return t==fader?&f:t==mute?&m:t==pan?&p:nullptr;}
    std::optional<Accepted> read(Target t){auto* a=get(t);return a?std::optional<Accepted>{*a}:std::nullopt;}
    std::optional<Accepted> apply(ControlWrite w){auto* a=get(w.target);if(!a||a->revision!=w.expectedRevision)return {};
        ++writes;a->value=w.value;++a->revision;return *a;}
};
int main(){
    using R=LearnCoordinator::Result;
    LearnCoordinator c;Registry restored;Port port;
    Source f{1,0,7,Family::cc},m{1,0,48,Family::note},p{1,0,10,Family::cc};
    assert(restored.upsert({1,p,port.pan})==Edit::ok);
    assert(c.activate(1,1,0,restored)&&c.attach(1,1));
    uint64_t seq=0;auto send=[&](Source s,uint8_t v,uint64_t ms){return c.receive({s,1,++seq,v},1,ms,port);};
    send(p,64,0);send(p,63,1);c.flush(port);assert(port.writes==1);
    assert(c.arm(port.fader,{{1,1,3}}));
    assert(send(f,10,2)==R::ignored); // pre-arm queued packet
    assert(send(f,20,3)==R::observing);
    assert(send(f,24,4)==R::pending);
    assert(port.writes==1&&c.accepted().entries().size()==1);
    auto t=*c.ticket();assert(c.candidate(t)->entries().size()==2);
    assert(send(f,127,5)==R::ignored);
    assert(c.complete(t,true)==CommitResult::applied&&c.accepted().entries().size()==2);
    assert(c.phase()==LearnPhase::idle&&send(f,100,6)==R::ignored);
    c.tick(187);assert(c.arm(port.mute,{{1,1,seq}}));
    assert(send(m,127,200)==R::pending);
    t=*c.ticket();assert(send(m,0,201)==R::ignored);
    assert(c.complete(t,true)==CommitResult::applied);
    assert(send(m,127,202)==R::performed&&port.m.value==1);
    send(m,0,203);
    // Durable commit preserves unrelated pan pickup and pending value.
    send(p,127,204);c.flush(port);assert(port.p.value==1);
    assert(c.arm(port.fader,{{1,1,seq}},2));
    assert(send(p,50,210)==R::observing);
    assert(send(p,40,211)==R::conflict);
    assert(c.replaceConflict()==R::pending);t=*c.ticket();
    assert(c.complete(t,false)==CommitResult::failed);
    assert(c.accepted().entries().size()==3);
    c.tick(392);
    assert(c.arm(port.fader,{{1,1,seq}},2));
    send(f,50,400);assert(send(f,60,401)==R::pending);
    t=*c.ticket();assert(c.changeContext(2));
    assert(c.complete(t,true)==CommitResult::stale&&c.needsReconcile());
    assert(c.reconcile(1,2));
    assert(c.detach(1,1)&&c.attach(1,2));
    assert(c.receive({m,1,999,127},2,500,port)==R::ignored);
    // Button release followed by a second held press DURING disk commit:
    // commit must not turn a repeated held message into an extra toggle.
    LearnCoordinator held;Registry empty;Port q;
    assert(held.activate(1,1,0,empty)&&held.attach(1,1));
    assert(held.arm(q.mute,{{1,1,0}}));
    assert(held.receive({m,1,1,127},1,1,q)==R::pending);
    assert(held.receive({m,1,2,0},1,2,q)==R::ignored);
    assert(held.receive({m,1,3,127},1,3,q)==R::ignored);
    assert(held.complete(*held.ticket(),true)==CommitResult::applied);
    assert(held.receive({m,1,4,127},1,4,q)==R::ignored&&q.writes==0);
    assert(held.receive({m,1,5,0},1,5,q)==R::ignored);
    assert(held.receive({m,1,6,127},1,6,q)==R::performed&&q.writes==1);
    std::cout<<"MIDI Learn coordinator transaction and performance contracts PASS\n";
}
