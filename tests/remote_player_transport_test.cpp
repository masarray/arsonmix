// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/remote/RemotePlayerTransport.h"
#include <cassert>
#include <iostream>
using namespace armix::remote;
using S=PlayerTransportState;using O=PlayerTransportOperation;using R=PlayerTransportResult;
int main(){
    PlayerTransportSnapshot owner;owner.workspace=0;owner.deviceEpoch=2;owner.deckGeneration=10;
    owner.activeSet=0;owner.current=1;owner.selected=1;owner.playTarget=1;owner.previousTarget=0;owner.nextTarget=2;
    owner.state=S::paused;owner.capabilities=31;
    unsigned calls=0;O last=O::play;PlayerTransportGateway gateway;
    gateway.bind([&]{return std::optional(owner);},[&](O op){++calls;last=op;return true;});
    auto v=gateway.state(0);assert(v&&v->allows(O::play)&&!v->busy);
    assert(decodePlayerTransportView(encodePlayerTransportView(*v))->context==v->context);
    assert(!decodePlayerTransportView("PLY_STATE\t0\t1\t1\tUNKNOWN\t31\t0\tIDLE"));
    assert(!decodePlayerTransportView("PLY_STATE\t0\t1\t1\tPLAYING\t32\t0\tIDLE"));
    assert(!decodePlayerTransportView("PLY_STATE\t0\t1\t1\tPLAYING\t31\t0\tPENDING"));
    auto initial=PlayerTransportRequest{1,0,v->context,O::play};
    assert(decodePlayerTransportRequest(encodePlayerTransportRequest(initial))->op==O::play);
    assert(!decodePlayerTransportRequest("PLYSET\t1\t0\t1\tPLAY\tfile"));
    assert(!decodePlayerTransportRequest("PLYSET\t1\t0\t1\tEXEC"));
    assert(!decodePlayerTransportRequest("PLYSET\t1\t0\t1\tPLAY\n"));
    assert(!decodePlayerTransportRequest("PLYSET\t18446744073709551616\t0\t1\tPLAY"));
    assert(gateway.begin(initial,0,100)==R::pending&&calls==1&&last==O::play);
    owner.state=S::ready;gateway.service(0,200);assert(gateway.result(1)==R::pending);
    owner.state=S::playing;gateway.service(0,250);assert(gateway.result(1)==R::accepted);
    assert(gateway.begin(initial,0,300)==R::rejected&&calls==1); // stale context
    v=gateway.state(0);assert(v&&!v->busy);
    assert(gateway.begin({2,0,v->context,O::next},0,300)==R::pending&&calls==2);
    owner.preparingTransition=true;owner.pending=2;gateway.service(0,400);
    assert(gateway.result(2)==R::pending&&owner.current==1);
    owner.preparingTransition=false;owner.pending=-1;owner.current=2;++owner.transitionCommit;owner.selected=2;
    gateway.service(0,500);assert(gateway.result(2)==R::accepted); // same A/B generation, actual transition commit
    // Repeat CURRENT via queue must never acknowledge old PCM as new.
    v=gateway.state(0);assert(v);
    assert(gateway.begin({3,0,v->context,O::next},0,600)==R::pending&&calls==3);
    gateway.service(0,650);assert(gateway.result(3)==R::pending);
    ++owner.transitionCommit;gateway.service(0,700);assert(gateway.result(3)==R::accepted);
    v=gateway.state(0);
    assert(gateway.begin({4,0,v->context,O::previous},0,800)==R::pending&&calls==4);
    gateway.localChanged();assert(gateway.result(4)==R::superseded);
    gateway.service(0,900);assert(gateway.result(4)==R::superseded);
    v=gateway.state(0);assert(v&&!v->busy);
    assert(gateway.begin({5,1,v->context,O::pause},0,1000)==R::rejected&&calls==4);
    assert(gateway.begin({6,0,v->context,O::pause},0,1000)==R::pending);
    owner.state=S::paused;gateway.service(0,1100);assert(gateway.result(6)==R::accepted);
    v=gateway.state(0);assert(gateway.begin({7,0,v->context,O::stop},0,1200)==R::pending);
    owner.state=S::stopped;gateway.service(0,1300);assert(gateway.result(7)==R::accepted);
    v=gateway.state(0);assert(gateway.begin({8,0,v->context,O::play},0,1400)==R::pending);
    ++owner.deviceEpoch;gateway.service(0,1450);assert(gateway.result(8)==R::superseded);
    v=gateway.state(0);assert(gateway.begin({9,0,v->context,O::play},0,1500)==R::pending);
    gateway.service(0,11499);assert(gateway.result(9)==R::pending);
    gateway.service(0,11500);assert(gateway.result(9)==R::outcomeUnknown);
    assert(decodePlayerTransportAck(encodePlayerTransportAck("PLY_RESULT",9,R::outcomeUnknown),"PLY_RESULT")->result==R::outcomeUnknown);
    assert(!decodePlayerTransportAck("PLY_RESULT\t9\tIDLE","PLY_RESULT"));
    std::cout<<"ARSONLINK_PLAYER_TYPED_HOST_RECEIPTS_PASS\n";
}
