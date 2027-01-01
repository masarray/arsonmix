// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/SessionFxCaptureBatch.h"
#include "../src/SessionCheckpointCadence.h"
#include "../engine/builtin_fx/vocal_delay/SingerWorkflow.h"
#include <cassert>
#include <string>
#include <iostream>

int main(){
    using namespace armix::session;
    SessionFxCaptureBatch<std::string> batch;
    int bank=1,first=2,last=3;
    batch.bind(1,2,&bank);const auto ticket=batch.ticket();
    assert(ticket&&batch.put(&first,"FX state A",10));
    // One slow slot remains pending; the earlier immutable state survives.
    for(int i=0;i<1000;++i){
        batch.bind(1,2,&bank);
        assert(batch.ticket()==ticket&&batch.size()==1&&*batch.find(&first)=="FX state A");
        assert(!batch.find(&last));
    }
    assert(!batch.put(&first,"stale overwrite",15));
    assert(!batch.put(&last,"too large",decltype(batch)::singleBudget+1));
    assert(batch.put(&last,"FX state B",10));
    const auto finished=batch.take();
    assert(finished.size()==2&&finished.at(&first)=="FX state A"&&finished.at(&last)=="FX state B");
    batch.bind(1,2,&bank);
    assert(batch.ticket()!=ticket&&batch.size()==0);
    assert(batch.put(&first,"new exact state",15));
    const auto oldTicket=batch.ticket();
    batch.bind(1,3,&bank);
    assert(batch.ticket()!=oldTicket&&batch.size()==0);

    // A device restart is not a project switch. A fresh epoch/graph must
    // receive a new isolated worker ticket, discarding all earlier cached
    // bytes, while a genuinely different project cannot adopt the file Save.
    ProjectSaveBinding binding{1,3,9};
    using Binding=ProjectSaveBinding::Change;
    assert(binding.matchesWorkspace(9));
    assert(batch.put(&first,"pre-reconnect state",19));
    const auto preReconnectTicket=batch.ticket();
    assert(binding.observe(2,3,9)==Binding::rebind);
    batch.clear();batch.bind(2,3,&bank);
    assert(batch.ticket()!=preReconnectTicket&&batch.size()==0);
    assert(binding.observe(2,3,9)==Binding::same);
    assert(binding.observe(2,4,9)==Binding::rebind);
    assert(binding.observe(2,4,10)==Binding::differentWorkspace);
    assert(binding.workspace==9&&binding.epoch==2&&binding.graph==4);

    SessionCheckpointCadence automatic;
    CheckpointStamp stamp{};stamp.epoch=1;stamp.graph=2;
    unsigned fullAttempts=0;
    for(std::uint64_t t=0;t<=120000;t+=100){
        stamp.opaqueFxRevision=t/100;
        fullAttempts+=automatic.observe(t,true,true,stamp,10000);
    }
    assert(fullAttempts>=10);
    SessionCheckpointCadence pending;
    assert(!pending.observe(0,true,true,stamp,10000));
    assert(pending.observe(2000,true,true,stamp,10000));
    pending.pending(2000);++stamp.opaqueFxRevision;
    assert(!pending.observe(2249,true,true,stamp,10000));
    assert(pending.observe(2250,true,true,stamp,10000)); // fresh edits don't starve admitted snapshot
    GracefulCheckpointLifecycle close(0);
    using A=GracefulCheckpointLifecycle::Action;
    close.progress(11000);
    assert(close.observe(12000,false,stamp,1)==A::capture);
    close.beginCapture(stamp,1);close.pending();
    assert(close.observe(23000,false,stamp,1)==A::fail); // stalled, not unbounded

    using namespace armix::builtin_fx::vocal_delay;
    NativeSession session;State init{};init.continuous=freshInsertSettings();
    assert(session.prepareStopped(48000.,{1,1,1,1},init));
    SingerControl ctrl;assert(ctrl.attach(session.acceptedSnapshot()));
    auto firstSettings=init.continuous;firstSettings.echo=.2f;
    assert(ctrl.offer(session.acceptedSnapshot(),firstSettings));
    ctrl.service(session);
    StateCodec::Bytes bytes{};
    for(int i=0;i<1000;++i){
        session.consumeRealtimeEdits();
        auto latest=init.continuous;latest.echo=(i%2)?.2f:.3f;
        assert(ctrl.offer(session.acceptedSnapshot(),latest));ctrl.service(session);
        assert(!session.save(bytes)); // strict rack/Show state remains pending
        assert(ctrl.checkpoint(session.acceptedSnapshot(),bytes));
        State decoded{};assert(StateCodec::decode(bytes.data(),bytes.size(),decoded));
        assert(decoded.continuous.echo==latest.echo&&!decoded.continuous.hit);
    }
    auto foreign=session.acceptedSnapshot();foreign.lease.epoch++;
    assert(!ctrl.checkpoint(foreign,bytes));
    session.consumeRealtimeEdits();ctrl.service(session);
    assert(session.quiescent()&&!ctrl.pending()&&session.save(bytes));
    std::cout<<"PASS: transaction isolation, autosave progress, 1000 pending Vocal Delay authored snapshots\n";
}
