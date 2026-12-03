// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/midi/MidiControlCore.h"
#include <cassert>
#include <iostream>
#include <thread>
using namespace armix::midi;
int main(){
    auto cc=decode({1,1,1,0xb3,7,100});
    assert(cc&&cc->source.channel==3&&cc->value==100);
    assert(!decode({1,1,1,0xb0,123,0}));
    assert(!decode({1,1,1,0xf8,0,0}));
    assert(!decode({1,1,1,0xb0,7,128}));
    assert(decode({1,1,1,0x90,48,0})->value==0);
    assert(decode({1,1,1,0x80,48,100})->value==0);
    Ingress<4> q;
    for(uint64_t i=1;i<=4;++i)assert(q.push({1,1,i,0xb0,7,0}));
    assert(!q.push({1,1,5,0xb0,7,0})&&q.takeLoss()==1);
    for(uint64_t i=1;i<=4;++i)assert(q.pop()->sequence==i);
    assert(!q.pop()&&q.takeLoss()==0);
    Ingress<1024> stress;
    std::atomic<bool> done{false};
    std::thread writer([&]{for(uint64_t i=1;i<=100000;++i)stress.push({1,1,i,0xb0,7,0});done.store(true);});
    uint64_t last=0,count=0;
    do{while(auto p=stress.pop()){assert(p->sequence>last);last=p->sequence;++count;}}while(!done.load());
    while(auto p=stress.pop()){assert(p->sequence>last);last=p->sequence;++count;}
    writer.join();assert(count+stress.takeLoss()==100000);
    Target fader{5,123,Param::fader}, pan{5,123,Param::pan}, mute{5,123,Param::mute};
    Registry reg;Mapping m{1,cc->source,fader};
    assert(reg.upsert(m)==Edit::ok);
    assert(reg.upsert({2,cc->source,pan})==Edit::conflict);
    assert(reg.entries().size()==1&&reg.entries()[0].target==fader);
    auto other=cc->source;other.binding=2;
    assert(reg.upsert({2,other,pan})==Edit::ok);
    assert(reg.upsert({3,cc->source,pan},Conflict::replace)==Edit::ok&&reg.entries().size()==1);
    assert(reg.erase(3)==Edit::ok&&reg.erase(3)==Edit::missing);
    Learn l;assert(l.arm(fader,10,1));
    auto e=*cc;e.sequence=2;e.value=20;
    assert(!l.observe(e,10));
    e.sequence++;e.value=21;assert(!l.observe(e,10));
    e.sequence++;e.value=23;assert(!l.observe(e,11));assert(l.observe(e,10));
    assert(l.beginCommit()&&!l.cancel()&&l.finish());
    assert(l.arm(mute,11,4));e.sequence=5;e.value=127;assert(l.observe(e,11));assert(l.cancel());
    Pickup p;assert(!p.feed(100,.25));assert(!p.feed(90,.25));
    auto anchor=p.feed(20,.25);assert(anchor&&*anchor==.25&&p.tracking());
    assert(p.feed(0,.25)==0);assert(p.feed(127,0)==1);
    p.reset();assert(!p.feed(0,.5));assert(!p.feed(10,.5));assert(p.feed(100,.5)==.5);
    p.reset();assert(!p.feed(127,.1));assert(!p.feed(120,.1));
    Toggle t;assert(!t.feed(127,Family::note));assert(!t.feed(0,Family::note));assert(t.feed(127,Family::note));assert(!t.feed(127,Family::note));
    t.reset();assert(!t.feed(0,Family::cc));assert(t.feed(64,Family::cc));assert(!t.feed(50,Family::cc));assert(!t.feed(20,Family::cc));assert(t.feed(64,Family::cc));
    Coalescer<4> c;std::vector<Intent> out;auto emit=[&](Intent i){out.push_back(i);};
    c.add({fader,1,.1},emit);c.add({pan,1,.2},emit);c.add({fader,1,.3},emit);
    assert(out.empty());c.add({mute,1,1},emit);
    assert(out.size()==3&&out[0].value==.3&&out[1].target==pan&&out[2].target==mute);
    c.add({fader,1,.4},emit);c.add({fader,2,.6},emit);c.flush(emit);
    assert(out.size()==4&&out[3].context==2);
    c.add({fader,2,.9},emit);c.discard();c.flush(emit);assert(out.size()==4);
    const auto bend=decode({1,1,1,0xe4,127,127});
    assert(bend&&bend->source.family==Family::pitchBend&&bend->source.channel==4&&bend->source.number==0&&bend->value==16383);
    Registry hires;
    Source hi{1,0,7,Family::cc},lo{1,0,39,Family::cc};
    assert(hires.upsert({1,hi,{1,10,Param::fader},Mode::cc14})==Edit::ok);
    assert(hires.upsert({2,lo,{1,11,Param::pan}})==Edit::conflict);
    assert(hires.upsert({2,lo,{1,11,Param::pan}},Conflict::replace)==Edit::ok&&hires.entries().size()==1);
    assert(!valid(Mapping{3,lo,{1,11,Param::pan},Mode::cc14}));
    assert(!valid(Mapping{3,bend->source,{1,11,Param::mute}}));
    std::cout<<"MIDI core contracts PASS\n";
}
