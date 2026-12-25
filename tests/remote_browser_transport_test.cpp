// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/remote/NativeRemoteBrowserTransport.h"
#include <cassert>
#include <iostream>
using namespace armix::remote;
using R=BrowserTransportResult;
int main(){
    // Pure synthetic receipt test; never starts a browser or constructs PCM.
    armix::browser::MediaTransportReceipt meter;
    bool ready=true,busy=false;unsigned starts=0;
    NativeRemoteBrowserTransport gateway;
    gateway.configure([&]{return meter.observe(ready,busy);},[&](auto context,auto revision)->std::optional<BrowserMediaObservation>{
        const auto v=meter.observe(ready,busy);
        if(!v.ready||v.busy||v.context!=context||v.revision!=revision)return {};
        ++starts;busy=true;meter.submitted();return meter.observe(ready,busy);
    });
    const auto initial=gateway.state(0).value();
    assert(initial.ready&&!initial.busy&&initial.result==R::idle&&initial.workspace==0);
    assert(decodeBrowserTransportView(encodeBrowserTransportView(initial))==initial);
    BrowserTransportIntent q{1,0,initial.context,initial.revision};
    const auto parsed=decodeBrowserToggle(encodeBrowserToggle(q));assert(parsed&&parsed->sequence==1&&parsed->workspace==0);
    assert(!decodeBrowserToggle("BSET\t1\t0\t1\t2\tURL"));
    assert(!decodeBrowserToggle("BSET\t0\t0\t1\t2")&&!decodeBrowserToggle("BSET\t1\t0\t0\t2"));
    assert(!decodeBrowserToggle("BSET\t18446744073709551616\t0\t1\t2"));
    assert(!decodeBrowserTransportView("BSTATE\t0\t1\t2\t1\t0\tPLAYING\thttps://example.org"));
    assert(!decodeBrowserTransportAck("BROWSER_ACK\t1\tIDLE","BROWSER_ACK"));
    assert(gateway.begin(q,9)==R::rejected&&starts==0);
    assert(gateway.begin(q,0)==R::pending&&starts==1);
    assert(gateway.result(1)==R::pending&&gateway.result(9)==R::outcomeUnknown);
    assert(gateway.begin({2,0,initial.context,initial.revision},0)==R::rejected&&starts==1);
    gateway.service(0);assert(gateway.result(1)==R::pending);
    busy=false;meter.complete(R::playing);gateway.service(0);
    const auto ack=decodeBrowserTransportAck(encodeBrowserTransportAck("BROWSER_RESULT",1,gateway.result(1)),"BROWSER_RESULT");
    assert(ack&&ack->ticket==1&&ack->result==R::playing);
    const auto first=gateway.state(0).value();assert(first.result==R::playing&&!first.busy);
    assert(gateway.begin({1,0,first.context,first.revision},0)==R::rejected); // replay
    assert(gateway.begin({2,0,initial.context,initial.revision},0)==R::rejected); // stale read
    assert(gateway.begin({2,0,first.context,first.revision},0)==R::pending);
    // User navigation invalidates exact in-flight context. A late broker
    // response cannot be painted as remote success on the changed page.
    meter.contextChanged();gateway.service(0);assert(gateway.result(2)==R::outcomeUnknown);
    busy=false;meter.complete(R::paused);assert(gateway.state(0)->result==R::idle);
    const auto next=gateway.state(0).value();
    assert(gateway.begin({3,0,next.context,next.revision},0)==R::pending);
    busy=false;meter.complete(R::blocked);gateway.service(0);assert(gateway.result(3)==R::blocked);
    const auto next2=gateway.state(0).value();assert(gateway.begin({4,0,next2.context,next2.revision},0)==R::pending);
    gateway.service(1);assert(gateway.result(4)==R::outcomeUnknown); // workspace changed
    busy=false;ready=false;meter.contextChanged();
    const auto off=gateway.state(0).value();assert(!off.ready&&gateway.begin({5,0,off.context,off.revision},0)==R::rejected);
    gateway.reset();assert(gateway.result(4)==R::outcomeUnknown&&starts==4);
    std::cout<<"ARSONLINK_BROWSER_TYPED_RECEIPT_CONTRACT_PASS\n";
}
