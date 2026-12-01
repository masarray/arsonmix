// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/enhancer/Control.h"
#include <array>
#include <atomic>
#include <thread>
#include <cstdio>
#include <cstdlib>
using namespace armix::builtin_fx::enhancer;
static void check(bool ok,const char* s){if(!ok){std::fprintf(stderr,"FAIL %s\n",s);std::exit(1);}}
int main(){
    for(unsigned i=0;i<1000;++i){
        Control c;check(c.prepare(48000,2,i+1),"prepare");
        auto p=Parameters::neutral();
        check(!c.submit({i+2,1,p}),"stale epoch");
        check(c.submit({i+1,1,p})&&!c.quiescent(),"submit");
        check(!c.submit({i+1,2,p}),"one outstanding");
        check(c.accepted().amount!=0,"not optimistic");
        float l=.1f,r=.1f;check(c.process(&l,&r,1),"process");
        check(!c.quiescent(),"unread ack not settled");
        Control::Ack a{};check(c.poll(a)&&a.applied&&a.revision==1,"ack");
        check(c.quiescent()&&c.accepted().amount==0&&c.revision()==1,"accepted");
        check(!c.submit({i+1,1,p}),"stale revision");
    }
    Control c;check(c.prepare(48000,2,1),"threaded prepare");
    std::atomic<bool> done=false;
    std::thread audio([&]{std::array<float,32> l{},r{};while(!done.load(std::memory_order_acquire)){if(!c.process(l.data(),r.data(),l.size()))std::abort();}});
    for(std::uint64_t i=1;i<=10000;++i){
        Parameters p;p.amount=float(i%101)/100;
        check(c.submit({1,i,p}),"thread submit");
        Control::Ack a{};while(!c.poll(a))std::this_thread::yield();
        check(a.applied&&a.revision==i&&c.accepted().amount==p.amount,"thread ack");
    }
    done.store(true,std::memory_order_release);audio.join();
    std::puts("PASS control: 1000 lifecycles, 10000 threaded edits");
}
