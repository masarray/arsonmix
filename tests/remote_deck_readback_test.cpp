// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/native_mixer/RemoteDeckReadback.h"
using namespace armix::native_mixer::remote_deck;
constexpr bool independentReceipts(){
    ReadbackGate g;
    if(g.canWrite()||g.observe(1,1,true)!=Readback::newSession||!g.canWrite())return false;
    if(!g.begin(1,11,Operation::faderDb)||g.canWriteFor(11,Operation::faderDb)||
       !g.canWriteFor(11,Operation::pan)||!g.canWriteFor(22,Operation::mute))return false;
    if(!g.begin(2,22,Operation::mute)||g.pendingCount()!=2)return false;
    if(g.ack(1,true,3)!=Receipt::waitingForReadback||g.ack(2,false,4)!=Receipt::rejected)return false;
    if(g.observe(1,2,true)!=Readback::advanced||g.pendingCount()!=2||
       g.observe(1,3,true)!=Readback::settled||g.pendingFor(11,Operation::faderDb)||
       !g.pendingFor(22,Operation::mute)||!g.canWriteFor(33,Operation::solo))return false;
    if(g.observe(1,4,true)!=Readback::settled||g.pendingCount()!=0||
       g.observe(1,3,true)!=Readback::ignored)return false;
    if(!g.begin(3,33,Operation::pan)||!g.timeout(3)||!g.pendingFor(33,Operation::pan)||
       !g.canWriteFor(44,Operation::faderDb)||g.observe(1,5,true)!=Readback::advanced||
       !g.pendingFor(33,Operation::pan)||g.timeout(3)||
       g.ack(3,true,6)!=Receipt::waitingForReadback||g.observe(1,6,true)!=Readback::settled)return false;
    g.retire();
    return !g.canWrite()&&g.observe(1,7,true)==Readback::ignored&&
        g.observe(2,1,true)==Readback::newSession&&g.canWrite();
}
constexpr bool bounded(){
    ReadbackGate g;g.observe(1,1,true);
    for(std::uint64_t i=1;i<=16;++i)if(!g.begin(i,i,Operation::mute))return false;
    if(g.canWrite()||g.begin(17,99,Operation::solo)||!g.forgetMissingTarget(5)||!g.canWrite())return false;
    return g.begin(17,99,Operation::solo)&&g.observe(1,2,false)==Readback::disconnected&&g.pendingCount()==0&&!g.canWrite()&&
        channelsPerBank(300)==2&&channelsPerBank(10000)==8&&bankStart(100,100,8)==96;
}
static_assert(independentReceipts());static_assert(bounded());
