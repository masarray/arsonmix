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
    // Relative encoders: repeated identical increments accumulate, external
    // edits discard stale deltas, neutral values are inert, and context fences.
    for(const auto mode:{Mode::relativeTwosComplement,Mode::relativeBinaryOffset,Mode::relativeSignMagnitude}){
        Runtime rr;FakePort v;Registry enc;
        assert(enc.upsert({1,f,v.fader,mode})==Edit::ok);
        assert(enc.upsert({2,m,v.mute,mode})==Edit::invalid);
        assert(rr.setContext(1,1)&&rr.publish(enc,1,1)&&rr.connect(1,1));
        const uint8_t plus=mode==Mode::relativeBinaryOffset?65:1;
        const uint8_t minus=mode==Mode::relativeTwosComplement?127:mode==Mode::relativeBinaryOffset?63:65;
        rr.receive({f,1,1,plus},1,v);rr.receive({f,1,2,plus},1,v);rr.flush(v);
        assert(std::abs(v.a.value-(.25+2./127.))<1e-9&&v.writes==1);
        rr.receive({f,1,3,minus},1,v);v.a={.6,v.a.revision+1};
        rr.receive({f,1,4,plus},1,v);rr.flush(v);
        assert(std::abs(v.a.value-(.6+1./127.))<1e-9&&v.writes==2);
        rr.receive({f,1,5,plus},1,v);assert(rr.setContext(1,2));rr.flush(v);assert(v.writes==2);
    }
    // Native semitones / stepped VST parameters retain pickup.
    {
        Runtime rr;FakePort v;Registry stepped;v.a.value=.5;v.a.steps=13;
        assert(stepped.upsert({1,f,v.fader})==Edit::ok);
        assert(rr.setContext(1,1)&&rr.publish(stepped,1,1)&&rr.connect(1,1));
        rr.receive({f,1,1,0},1,v);rr.receive({f,1,2,64},1,v);rr.flush(v);
        assert(rr.tracking(f)&&v.a.value==.5);
        rr.receive({f,1,3,76},1,v);rr.flush(v);
        assert(rr.tracking(f)&&std::abs(v.a.value-7./12)<1e-9);
        rr.receive({f,1,4,85},1,v);rr.flush(v);
        assert(rr.tracking(f)&&std::abs(v.a.value-8./12)<1e-9);
        assert(stepped.upsert({1,f,v.fader,Mode::relativeTwosComplement,{20,70,false}})==Edit::ok);
        assert(rr.publish(stepped,1,1));
        rr.receive({f,1,5,1},1,v);rr.flush(v);
        assert(std::abs(v.a.value-8./12)<1e-9);
        rr.receive({f,1,6,127},1,v);rr.flush(v);
        assert(std::abs(v.a.value-7./12)<1e-9);
    }
    // Native high-resolution messages share pickup but retain all 14 bits.
    {
        Runtime rr;FakePort v;Registry high;
        Source hi{1,0,7,Family::cc},lo{1,0,39,Family::cc};
        assert(high.upsert({1,hi,v.fader,Mode::cc14})==Edit::ok);
        assert(rr.setContext(1,1)&&rr.publish(high,1,1)&&rr.connect(1,1));
        uint64_t sequence=0;auto event=[&](Source s,uint16_t n){rr.receive({s,1,++sequence,n},1,v);};
        event(lo,0);rr.flush(v);assert(v.writes==0);
        event(hi,0);event(hi,32);event(lo,0);rr.flush(v);assert(rr.tracking(hi));
        const auto accepted=v.a.value;event(lo,1);rr.flush(v);assert(v.a.value>accepted&&v.a.value-accepted<.001);
        assert(rr.setContext(1,2));rr.receive({lo,1,++sequence,127},2,v);rr.flush(v);assert(v.a.value>accepted&&v.a.value-accepted<.001);
    }
    {
        Runtime rr;FakePort v;Registry high;Source pb{1,0,0,Family::pitchBend};
        assert(high.upsert({1,pb,v.fader})==Edit::ok);
        assert(rr.setContext(1,1)&&rr.publish(high,1,1)&&rr.connect(1,1));
        rr.receive({pb,1,1,0},1,v);rr.receive({pb,1,2,4096},1,v);rr.flush(v);assert(rr.tracking(pb));
        rr.receive({pb,1,3,16383},1,v);rr.flush(v);assert(v.a.value==1);
    }
    // Range and inversion use the same accepted readback and never jump
    // during pickup, even when another owner moves outside the range.
    {
        Runtime rr;FakePort v;Registry ranges;v.a.value=.5;
        assert(ranges.upsert({1,f,v.fader,Mode::pickup,{25,75,true}})==Edit::ok);
        assert(rr.setContext(1,1)&&rr.publish(ranges,1,1)&&rr.connect(1,1));
        rr.receive({f,1,1,0},1,v);rr.receive({f,1,2,64},1,v);rr.flush(v);
        assert(std::abs(v.a.value-.5)<1e-9);
        rr.receive({f,1,3,127},1,v);rr.flush(v);assert(std::abs(v.a.value-.25)<1e-9);
        v.a={.9,v.a.revision+1};const auto writes=v.writes;
        rr.receive({f,1,4,0},1,v);rr.receive({f,1,5,127},1,v);rr.flush(v);assert(v.writes==writes);
        assert(ranges.upsert({1,f,v.fader,Mode::relativeTwosComplement,{25,75,true}})==Edit::ok);
        assert(rr.publish(ranges,1,1));v.a={.5,v.a.revision+1};
        rr.receive({f,1,6,1},1,v);rr.flush(v);assert(std::abs(v.a.value-(.5-.5/127.))<1e-9);
        assert(!valid(Mapping{2,m,v.mute,Mode::pickup,{10,90,false}}));
        assert(!valid(Mapping{2,f,v.fader,Mode::pickup,{90,10,false}}));
    }
    {
        struct AsyncPort {
            Accepted state{.25,1};uint64_t serial=0;unsigned writes=0;
            std::optional<Accepted> read(Target){return state;}
            std::optional<Accepted> apply(ControlWrite w){
                if(w.expectedRevision!=state.revision)return {};
                state.pendingTicket=++serial;state.pendingValue=w.value;++writes;return state;
            }
            void settle(bool ok){state.settledTicket=state.pendingTicket;state.settledOk=ok;state.pendingTicket=0;
                if(ok){state.value=state.pendingValue;state.settledValue=state.value;++state.revision;}}
        } a;
        Runtime rr;Registry maps;Target target{1,10,Param::fader};
        assert(maps.upsert({1,f,target,Mode::relativeTwosComplement})==Edit::ok);
        assert(rr.setContext(1,1)&&rr.publish(maps,1,1)&&rr.connect(1,1));
        rr.receive({f,1,1,1},1,a);rr.flush(a);assert(a.state.value==.25&&a.state.pendingTicket);
        rr.receive({f,1,2,1},1,a);rr.flush(a);assert(std::abs(a.state.pendingValue-(.25+2./127.))<1e-9&&a.state.value==.25);
        a.settle(true);rr.receive({f,1,3,1},1,a);rr.flush(a);assert(std::abs(a.state.pendingValue-(.25+3./127.))<1e-9);
        a.settle(false);rr.receive({f,1,4,1},1,a);rr.flush(a);assert(std::abs(a.state.pendingValue-(.25+3./127.))<1e-9);
        assert(rr.setContext(1,2));rr.receive({f,1,5,1},2,a);rr.flush(a);assert(a.writes==4);
    }
    {
        struct ActionPort {
            unsigned hits=0,reads=0;
            std::optional<Accepted> read(Target){++reads;return {};}
            std::optional<Accepted> apply(ControlWrite){assert(false);return {};}
            Param expected=Param::panic;
            bool trigger(Target t){assert(t.param==expected&&t.channel==10);++hits;return true;}
        } p;
        Runtime rr;Registry maps;Target panic{1,10,Param::panic};
        assert(maps.upsert({1,m,panic})==Edit::ok);
        assert(rr.setContext(1,1)&&rr.publish(maps,1,1)&&rr.connect(1,1));
        rr.receive({m,1,1,127},1,p);rr.receive({m,1,2,0},1,p);
        rr.receive({m,1,3,127},1,p);rr.receive({m,1,4,127},1,p);assert(p.hits==1&&p.reads==0);
        rr.receive({m,1,5,0},1,p);rr.receive({m,1,6,127},1,p);assert(p.hits==2);
        // PFL learns a fixed, edge-triggered button (no oscillator-like repeats or scalar route writes).
        Runtime pfl;Registry cues;Target target{1,10,Param::pflToggle};
        assert(valid(target));target.banked=true;assert(!valid(target));target.banked=false;
        assert(cues.upsert({1,m,target})==Edit::ok);
        assert(pfl.setContext(1,1)&&pfl.publish(cues,1,1)&&pfl.connect(1,1));
        p.expected=Param::pflToggle;p.hits=0;
        pfl.receive({m,1,1,0},1,p);pfl.receive({m,1,2,127},1,p);pfl.receive({m,1,3,127},1,p);
        pfl.receive({m,1,4,0},1,p);pfl.receive({m,1,5,127},1,p);assert(p.hits==2&&p.reads==0);
        assert(pfl.setContext(1,2));pfl.receive({m,1,6,127},1,p);assert(p.hits==2);
    }
    std::cout<<"MIDI runtime admission, pickup and context contracts PASS\n";
}
