// SPDX-License-Identifier: AGPL-3.0-only
#include "ScalarGestureQueue.h"
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace armix::native_mixer;
static void check(bool ok,const char* msg){if(!ok){std::cerr<<msg<<'\n';std::exit(1);}}
int main(){
    ScalarGestureQueue q;const ScalarContext a{4,5,6},b{4,5,7};
    const ScalarTarget x{9007199254740993ULL,0,ScalarOp::fader},y{12,9223372036854775808ULL,ScalarOp::wireGain};
    for(int i=0;i<100000;++i)check(q.push({a,x,double(i),false}),"coalesce");
    check(q.size()==1&&!q.take(31,0),"throttle");
    check(q.push({a,y,-4,true})&&q.push({a,x,-2,true}),"final writer");
    auto first=q.take(31,0);check(first&&first->target==x&&first->final&&first->value==-2,"final bypass and FIFO");
    auto second=q.take(31,31);check(second&&second->target==y&&second->value==-4,"independent edge final survives");
    check(q.push({a,x,1,false})&&q.push({b,y,2,true}),"context entries");q.retain(b);
    check(q.size()==1&&q.take(0,0)->context==b,"roster fencing");
    check(q.push({a,x,1,false})&&q.push({a,y,2,true}),"view change");q.dropUnfinished();
    check(q.size()==1&&q.take(0,0)->target==y,"retain released writer only");
    for(std::size_t i=1;i<=q.capacity;++i)check(q.push({a,{i,0,ScalarOp::fader},0,true}),"bounded capacity");
    check(!q.push({a,{65,0,ScalarOp::fader},0,true}),"reject explicit overflow");
    check(q.push({a,{1,0,ScalarOp::fader},-7,true})&&q.take(0,0)->value==-7,"full mailbox can coalesce");
    q.clear();check(!q.take(100,0)&&!q.push({a,x,std::numeric_limits<double>::quiet_NaN(),true}),"clear and nonfinite rejection");
    std::cout<<"PASS: 100000 coalesced updates, exact uint64 targets, final/FIFO/throttle, stale-context fencing and bounded capacity\n";
}
