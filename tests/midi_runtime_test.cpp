// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/midi/MidiRuntime.h"
#include <cassert>
#include <iostream>
using namespace armix::midi;
struct FakePort {
    Target fader{1,10,Param::fader},mute{1,10,Param::mute};
    Accepted a{.25,1},b{0,1};
    unsigned writes=0;bool unavailable=false;
    std::optional<Accepted> read(Target t) const {
        if(unavailable)return {};
        if(t==fader)return a;
        if(t==mute)return b;
        return {};
    }
    std::optional<Accepted> apply(ControlWrite c){
        if(unavailable)return {};
        auto* x=c.target==fader?&a:c.target==mute?&b:nullptr;
        if(!x||c.expectedRevision!=x->revision)return {};
        ++writes;x->value=c.value;++x->revision;return *x;
    }
};
int main(){
    FakePort p;Runtime r;Registry maps;
    Source f{1,0,7,Family::cc},m{1,0,48,Family::note};
    assert(maps.upsert({1,f,p.fader})==Edit::ok);
    assert(maps.upsert({2,m,p.mute})==Edit::ok);
    assert(r.setContext(1,1)&&r.publish(maps,1,1)&&r.connect(1,1));
    uint64_t seq=0;
    auto send=[&](Source s,uint8_t v){r.receive({s,1,++seq,v},1,p);};
    send(f,100);send(f,90);r.flush(p);assert(p.writes==0);
    send(f,20);r.flush(p);assert(p.a.value==.25&&p.writes==1);
    const auto tracked=r.statusRevision();assert(r.tracking(f)&&tracked>0);
    send(f,0);send(f,127);r.flush(p);assert(p.a.value==1&&p.writes==2);
    assert(r.statusRevision()==tracked);
    send(m,0);send(m,127);send(m,127);send(m,0);send(m,127);
    assert(p.b.value==0&&p.writes==4);
    // GUI moves target externally. Existing hardware cannot jump.
    p.a={.1,p.a.revision+1};send(f,100);send(f,90);r.flush(p);assert(p.a.value==.1&&p.writes==4);
    assert(!r.tracking(f)&&r.statusRevision()>tracked);
    send(f,0);r.flush(p);assert(p.a.value==.1&&p.writes==5);
    send(f,80); // pending; invalidate old context before dispatch
    assert(r.setContext(1,2));r.flush(p);assert(p.writes==5);
    send(f,127);r.flush(p);assert(p.writes==5); // stale context
    assert(r.fenceEndpoint(1,1));assert(!r.connect(1,1));assert(r.connect(1,2));
    r.receive({m,1,999,127},2,p);assert(p.writes==5);
    r.receive({m,2,1,0},2,p);r.receive({m,2,2,127},2,p);assert(p.b.value==1&&p.writes==6);
    r.suppress(m);r.receive({m,2,3,0},2,p);r.receive({m,2,4,127},2,p);
    assert(p.writes==6);r.suppress({});
    r.receive({m,2,5,127},2,p);assert(p.writes==6);
    r.receive({m,2,6,0},2,p);r.receive({m,2,7,127},2,p);assert(p.writes==7);
    assert(!r.setContext(1,1));assert(!r.setContext(2,2));assert(r.setContext(2,3));
    assert(!r.publish(maps,1,3)&&!r.publish(maps,2,3));
    r.receive({m,2,8,0},3,p);r.receive({m,2,9,127},3,p);assert(p.writes==7);
    // Learning a button must not reset another fader on the same device.
    Runtime independent;FakePort q;
    assert(independent.setContext(1,1)&&independent.publish(maps,1,1)&&independent.connect(1,1));
    independent.receive({f,1,1,0},1,q);
    independent.receive({f,1,2,32},1,q);
    independent.flush(q);
    assert(q.writes==1);
    independent.suppress(m);
    independent.receive({f,1,3,127},1,q);independent.flush(q);
    assert(q.writes==2&&q.a.value==1);
    independent.suppress({});
    independent.receive({f,1,4,0},1,q);independent.flush(q);
    assert(q.writes==3&&q.a.value==0);
    std::cout<<"MIDI runtime admission, pickup and context contracts PASS\n";
}
