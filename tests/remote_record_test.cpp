// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/remote/RemoteRecord.h"
#include <cassert>
#include <iostream>
using namespace armix::remote;
using O=RecordOperation;using S=RecordState;using R=RecordResult;
int main(){
    RecordSnapshot s;s.state=S::unavailable;
    unsigned calls=0,cancels=0;
    RecordGateway g;
    g.bind([&]{return std::optional(s);},[&](O op,const RecordSnapshot& accepted){
        ++calls;assert(accepted.intent==s.intent);++s.intent;
        s.requested=op==O::start;if(op==O::stop)s.stopped=true;return s.intent;
    },[&](std::uint64_t intent){if(intent==s.intent){++cancels;++s.intent;s.requested=false;s.stopped=true;}});
    auto v=g.state(0);assert(v&&!v->allows(O::start));
    assert(g.begin({1,0,v->context,O::start},0,1)==R::rejected&&calls==0);
    s.state=S::ready;s.configured=true;s.capabilities=1;s.viewSequence=1;
    v=g.state(0);const auto stale=v->context;
    ++s.viewSequence;assert(g.begin({2,0,stale,O::start},0,1)==R::rejected&&calls==0);
    v=g.state(0);assert(g.begin({3,0,v->context,O::start},0,10)==R::pending);
    s.stopped=false;s.session=1;s.state=S::starting;s.capabilities=2;
    g.service(0,20);assert(g.result(3)==R::pending);
    s.state=S::recording;g.service(0,30);assert(g.result(3)==R::accepted);
    v=g.state(0);++s.seconds;assert(g.state(0)->context==v->context);
    const auto round=decodeRecordView(encodeRecordView(*g.state(0)));assert(round&&round->seconds==1);
    assert(g.begin({4,0,v->context,O::stop},0,40)==R::pending);
    s.state=S::stopping;g.service(0,50);assert(g.result(4)==R::pending);
    s.state=S::ready;s.capabilities=1;g.service(0,60);assert(g.result(4)==R::accepted);
    v=g.state(0);assert(g.begin({5,0,v->context,O::start},0,70)==R::pending);
    ++s.intent;g.service(0,80);assert(g.result(5)==R::superseded);g.reset();assert(cancels==0);
    s.requested=false;v=g.state(0);assert(g.begin({6,0,v->context,O::start},0,100)==R::pending);
    g.service(0,15100);assert(g.result(6)==R::outcomeUnknown&&cancels==1);
    s.state=S::ready;v=g.state(0);assert(g.begin({7,0,v->context,O::start},0,15200)==R::pending);
    g.reset();assert(cancels==2);
    assert(!decodeRecordRequest("RECSET\t1\t0\t1\tSTART\t/private/path"));
    assert(!decodeRecordRequest("RECSET\t1\t0\t1\tOPEN"));
    assert(!decodeRecordView("REC_STATE\t0\t1\t1\tRECORDING\t4\t0\tIDLE\t0"));
    std::cout<<"ARSONLINK_RECORD_TYPED_RECEIPTS_REVOKE_PASS\n";
}
