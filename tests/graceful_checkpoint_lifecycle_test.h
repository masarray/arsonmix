// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../src/SessionCheckpointCadence.h"
#include <cassert>

inline void checkGracefulCheckpointLifecycle() {
    using Lifecycle=armix::session::GracefulCheckpointLifecycle;
    using A=Lifecycle::Action;
    armix::session::CheckpointStamp stamp;stamp.epoch=7;stamp.graph=42;stamp.opaqueFxRevision=4;
    Lifecycle close(0);
    assert(close.observe(0,false,stamp,1)==A::capture);
    close.beginCapture(stamp,1);
    // A slow IO receipt cannot post quit or stall the UI timer. Simulate
    // 1000 further heartbeat events beyond the state-request deadline.
    unsigned heartbeats=0;
    for(std::uint64_t ms=20;ms<=20000;ms+=20){
        assert(close.observe(ms,true,stamp,1)==A::idle);++heartbeats;
    }
    assert(heartbeats==1000&&close.noticeDue(20000)&&!close.noticeDue(20001));
    close.complete(true);
    assert(close.observe(20001,false,stamp,1)==A::finish); // actual durable receipt

    Lifecycle edited(0);
    assert(edited.observe(0,false,stamp,1)==A::capture);
    edited.beginCapture(stamp,1);
    edited.complete(true);
    ++stamp.opaqueFxRevision;
    assert(edited.observe(250,false,stamp,1)==A::capture); // fresh vendor edit during IO
    edited.beginCapture(stamp,1);edited.complete(true);
    assert(edited.observe(500,true,stamp,2)==A::idle); // queued Open changed workspace
    assert(edited.observe(501,false,stamp,2)==A::capture);
    edited.beginCapture(stamp,2);edited.complete(true);
    assert(edited.observe(502,false,stamp,2)==A::finish);

    Lifecycle hung(0);
    assert(hung.observe(0,false,stamp,1)==A::capture);
    hung.beginCapture(stamp,1);hung.pending();
    assert(hung.observe(249,false,stamp,1)==A::idle);
    unsigned retries=0;
    for(std::uint64_t ms=250;ms<Lifecycle::deadlineMs;ms+=250){
        assert(hung.observe(ms,false,stamp,1)==A::capture);
        hung.beginCapture(stamp,1);hung.pending();++retries;
    }
    assert(retries==47&&hung.observe(Lifecycle::deadlineMs,false,stamp,1)==A::fail);
    Lifecycle failed(0);
    assert(failed.observe(0,false,stamp,1)==A::capture);
    failed.beginCapture(stamp,1);failed.complete(false);
    assert(failed.observe(1,false,stamp,1)==A::fail); // IO failure never closes
}
