// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/native_mixer/RemoteFxParameterReadback.h"

using namespace armix::native_mixer::remote_parameter;
constexpr bool proof(){
    Readback g;Target a{1,"fx","gain"},b{1,"fx","mix"},c{2,"other","gain"};
    g.select(1);
    if(!(!g.canWrite(a)))return false;
    if(!(g.observe(1,1,true)&&g.begin(a,5)&&!g.canWrite(a)&&g.canWrite(b)))return false;
    if(!(g.begin(b,6)&&g.begin(c,7)&&g.count()==3))return false;
    if(!(g.ack(5,3)&&g.ack(6,4)))return false;
    if(!(g.observe(1,2,true)&&g.count()==3))return false;
    if(!(g.observe(1,3,true)&&g.canWrite(a)&&!g.canWrite(b)&&g.count()==2))return false;
    if(!(!g.ack(5,3)&&g.observe(1,4,true)&&g.canWrite(b)&&g.count()==1))return false;
    if(!(g.observe(1,5,true)&&g.pending(c)))return false; // ordinary snapshot cannot retire unresolved request
    if(!(g.ack(7,6)&&g.observe(1,6,true)&&g.count()==0))return false;
    if(!(g.begin(a,8)&&g.observe(1,7,false)&&!g.canWrite(a)&&g.count()==0))return false;
    g.select(2);
    if(!(!g.observe(1,99,true)&&!g.ack(8,10)&&g.observe(2,1,true)&&g.canWrite(a)))return false;
    for(std::uint64_t i=1;i<=16;++i)if(!(g.begin({i,"fx","param"},i)))return false;
    if(!(!g.canWrite(c)&&!g.begin(c,17)&&g.count()==16))return false;
    return true;
}
static_assert(proof());
