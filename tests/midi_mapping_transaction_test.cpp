// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/midi/MidiMappingTransaction.h"
#include <cassert>
#include <iostream>
using namespace armix::midi;
int main(){
    Registry empty;MappingTransaction store;
    assert(store.activate(1,1,0,empty));
    Mapping m{1,{1,0,7,Family::cc},{1,10,Param::fader}};
    auto t=store.stageUpsert(m,0);assert(t&&store.busy());
    assert(store.accepted().entries().empty()&&store.candidate(*t)->entries().size()==1);
    assert(!store.stageRemove(1,0)&&!store.activate(2,2,0,empty));
    auto wrong=*t;++wrong.id;
    assert(store.complete(wrong,true)==CommitResult::unknown&&store.busy());
    assert(store.complete(*t,false)==CommitResult::failed&&!store.busy());
    assert(store.accepted().entries().empty()&&store.revision()==0);
    t=store.stageUpsert(m,0);assert(t);
    assert(store.complete(*t,true)==CommitResult::applied&&store.revision()==1);
    assert(store.accepted().entries().size()==1&&!store.stageRemove(1,0));
    auto conflict=m;conflict.id=2;conflict.target.channel=11;
    assert(!store.stageUpsert(conflict,1));
    t=store.stageUpsert(conflict,1,Conflict::replace);assert(t);
    assert(store.changeContext(2));
    assert(store.complete(*t,true)==CommitResult::stale);
    assert(store.revision()==2&&store.accepted().entries()[0].target.channel==11);
    assert(store.complete(*t,true)==CommitResult::unknown);
    t=store.stageRemove(2,2);assert(t);assert(store.complete(*t,true)==CommitResult::applied);
    assert(store.accepted().entries().empty()&&store.revision()==3);
    assert(store.activate(2,3,0,empty)&&store.revision()==0);
    assert(!store.stageUpsert(m,0));
    std::cout<<"MIDI durable mapping transaction contracts PASS\n";
}
