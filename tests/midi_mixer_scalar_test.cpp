// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/midi/MidiMixerScalar.h"
#include <cassert>
#include <iostream>
using namespace armix::midi;
struct E {
    using MidiChannelId=uint64_t;
    unsigned writes=0;float gain=1,pan=.3f;bool mute=false,solo=true;
    bool rackBypassed=false,globalBypassed=false,slotBypassed=false,sendOn=false;
    float trim=1,sum=1,sendLevel=1;
    bool setNativeMidiMain(uint64_t,uint64_t,uint64_t,Param p,double x){++writes;if(p==Param::mute)mute=x>=.5;else gain=gainFromTravel(x);return true;}
    bool setNativeInputGain(uint64_t,uint64_t,uint64_t,float g){++writes;trim=g;return true;}
    bool setNativeWireSumGain(uint64_t,uint64_t,uint64_t,float g){++writes;sum=g;return true;}
    bool setNativeWireGain(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t edge,float g){assert(edge==42);++writes;sendLevel=g;return true;}
    bool setNativeWireEnabled(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t edge,bool on){assert(edge==42);++writes;sendOn=on;return true;}
    bool setGlobalFxBypassed(uint64_t ep,uint64_t rev,bool b){assert(ep==1&&rev==2);++writes;globalBypassed=b;return true;}
    bool setNativeMidiFxSlot(uint64_t ep,uint64_t rev,uint64_t id,size_t slot,uint64_t insert,bool b){assert(ep==1&&rev==2&&id==3&&slot==4&&insert==42);++writes;slotBypassed=b;return true;}
    bool bypassNativeFxRack(uint64_t ep,uint64_t rev,uint64_t id,bool b){assert(ep==1&&rev==2&&id==3);++writes;rackBypassed=b;return true;}
    bool setNativeInputMix(uint64_t ep,uint64_t rev,uint64_t id,float g,float p){assert(ep==1&&rev==2&&id==3);++writes;gain=g;pan=p;return true;}
    bool setNativeBusMix(uint64_t ep,uint64_t rev,uint64_t id,float g,float p){return setNativeInputMix(ep,rev,id,g,p);}
    bool setNativeInputMuteSolo(uint64_t,uint64_t,uint64_t,bool m,bool s){++writes;mute=m;solo=s;return true;}
    bool setNativeBusMuteSolo(uint64_t ep,uint64_t rev,uint64_t id,bool m,bool s){return setNativeInputMuteSolo(ep,rev,id,m,s);}
};
int main(){
    for(size_t i=1;i<faderDb.size();++i){
        auto g=gainFromTravel(faderTravel[i]);assert(std::abs(20*std::log10(g)-faderDb[i])<1e-4);
        assert(std::abs(travelFromGain(g)-faderTravel[i])<1e-6);
    }
    assert(gainFromTravel(0)==0&&travelFromGain(0)==0);
    E e;MixerScalar s{1,2,3,1,.3f,false,false,true};
    assert(applyScalar(e,{1,3,Param::fader},s,.77)&&e.writes==0);
    assert(applyScalar(e,{1,3,Param::fader},s,.5)&&e.pan==.3f);
    assert(applyScalar(e,{1,3,Param::pan},s,.25)&&e.gain==1&&e.pan==-.5f);
    assert(applyScalar(e,{1,3,Param::mute},s,1)&&e.mute&&e.solo);
    s.gain=4;const auto before=e.writes;
    assert(applyScalar(e,{1,3,Param::fader},s,1)&&e.writes==before);
    assert(!applyScalar(e,{1,3,Param::pan},s,2));
    assert(!applyScalar(e,{1,3,Param::fxRackBypass},s,1));
    s.rackBypassAvailable=true;assert(normalized(s,Param::fxRackBypass)==0);
    assert(applyScalar(e,{1,3,Param::fxRackBypass},s,1)&&e.rackBypassed);
    s.rackBypassed=true;assert(normalized(s,Param::fxRackBypass)==1);
    assert(applyScalar(e,{1,3,Param::fxRackBypass},s,0)&&!e.rackBypassed);
    assert(binary(Param::fxRackBypass));
    assert(!valid(Target{1,3,Param::fxSlotBypass,0})&&!valid(Target{1,3,Param::mute,42}));
    assert(valid(Target{1,3,Param::fxSlotBypass,42}));
    assert(!applyScalar(e,{1,3,Param::fxSlotBypass,42},s,1));
    s.fxBypassAvailable=true;s.fxSlot=4;
    assert(applyScalar(e,{1,3,Param::fxSlotBypass,42},s,1)&&e.slotBypassed);
    assert(applyScalar(e,{1,3,Param::globalFxBypass},s,1)&&e.globalBypassed);
    assert(!applyScalar(e,{1,3,Param::inputTrim},s,1));
    s.trimAvailable=s.sumAvailable=s.sendAvailable=true;
    assert(applyScalar(e,{1,3,Param::inputTrim},s,1)&&std::abs(20*std::log10(e.trim)-24)<1e-4);
    assert(applyScalar(e,{1,3,Param::wireSum},s,0)&&e.sum==0);
    const Target send{1,3,Param::sendGain,0,false,42,9};
    assert(valid(send)&&applyScalar(e,send,s,1)&&std::abs(20*std::log10(e.sendLevel)-6)<1e-4);
    assert(applyScalar(e,{1,3,Param::sendEnabled,0,false,42,9},s,1)&&e.sendOn);
    assert(!valid(Target{1,3,Param::sendGain,0,false,42,3}));
    s.mainHost=true;s.mute=false;assert(applyScalar(e,{1,3,Param::mute},s,1)&&e.mute);
    assert(!applyScalar(e,{1,3,Param::pan},s,.25));
    std::cout<<"MIDI canonical scalar and fader travel contracts PASS\n";
}
