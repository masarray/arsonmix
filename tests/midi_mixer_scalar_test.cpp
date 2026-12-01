// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/midi/MidiMixerScalar.h"
#include <cassert>
#include <iostream>
using namespace armix::midi;
struct E {
    using MidiChannelId=uint64_t;
    unsigned writes=0;float gain=1,pan=.3f;bool mute=false,solo=true;
    bool rackBypassed=false;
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
    std::cout<<"MIDI canonical scalar and fader travel contracts PASS\n";
}
