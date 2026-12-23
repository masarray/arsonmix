// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/native_mixer/RemoteDeckReadback.h"
using namespace armix::native_mixer::remote_deck;
constexpr bool correlatedReceipt(){
    ReadbackGate m;
    if(m.observe(0,1,true)!=Readback::ignored||m.canWrite()||m.begin(1,2,Operation::faderDb))return false;
    if(m.observe(1,1,true)!=Readback::newSession||!m.canWrite())return false;
    if(!m.begin(7,9,Operation::faderDb)||m.canWrite()||!m.pendingFor(9,Operation::faderDb))return false;
    if(m.ack(6,true)!=Receipt::ignored||m.observe(1,2,true)!=Readback::advanced||m.canWrite())return false;
    if(m.ack(7,true)!=Receipt::waitingForReadback||m.canWrite()||m.observe(1,2,true)!=Readback::ignored)return false;
    if(m.observe(1,3,true)!=Readback::settled||!m.canWrite()||m.pending().ticket)return false;
    return !m.begin(7,9,Operation::faderDb)&&!m.begin(8,9,Operation::sendGain);
}
constexpr bool rejectionTimeoutAndLoss(){
    ReadbackGate m;m.observe(2,10,true);
    if(!m.begin(11,9,Operation::mute)||m.ack(11,false)!=Receipt::rejected||m.canWrite())return false;
    if(m.observe(2,10,true)!=Readback::ignored||m.observe(2,11,true)!=Readback::advanced||!m.canWrite())return false;
    if(!m.begin(12,9,Operation::pan)||!m.timeout(12)||m.canWrite()||m.ack(12,true)!=Receipt::ignored)return false;
    if(m.observe(2,12,true)!=Readback::advanced||!m.begin(13,9,Operation::solo))return false;
    if(m.observe(2,13,false)!=Readback::disconnected||m.canWrite()||m.pending().ticket)return false;
    if(m.ack(13,true)!=Receipt::ignored||m.observe(2,12,true)!=Readback::ignored)return false;
    if(m.observe(2,14,true)!=Readback::advanced||!m.canWrite())return false;
    m.retire();
    if(m.observe(2,15,true)!=Readback::ignored||m.canWrite())return false;
    return m.observe(3,1,true)==Readback::newSession&&m.canWrite()&&!m.begin(13,9,Operation::solo);
}
constexpr bool boundedBankAndInvalidData(){
    ReadbackGate m;m.observe(5,1,true);m.begin(1,4,Operation::faderDb);
    if(!m.forgetMissingTarget()||m.canWrite()||m.pending().ticket)return false;
    m.observe(5,2,true);m.invalidate();if(m.canWrite())return false;
    return m.observe(5,3,true)==Readback::advanced&&m.canWrite()&&
        channelsPerBank(340)==2&&channelsPerBank(1920)==8&&channelsPerBank(100)==1&&
        bankStart(299,300,8)==296&&bankStart(31,13,4)==12&&bankStart(7,0,4)==0;
}
static_assert(correlatedReceipt());
static_assert(rejectionTimeoutAndLoss());
static_assert(boundedBankAndInvalidData());
int main(){return 0;}
