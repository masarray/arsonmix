// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/midi/NativeMidiHost.h"
struct FakeEngine {
    using MidiChannelId=uint64_t;
    std::optional<armix::midi::MixerScalar> nativeMidiScalar(MidiChannelId){return {};}
    bool allOutputsDisarmed()const{return true;}
    uint64_t dryRoutingLabEpoch()const{return 1;}
    uint64_t outputArmRevision()const{return 2;}
    std::optional<armix::midi::MixerScalar> nativeMidiFxScalar(MidiChannelId,armix::midi::Param,uint64_t){return {};}
    std::optional<armix::midi::MixerScalar> nativeMidiSendScalar(MidiChannelId,uint64_t,uint64_t){return {};}
    std::vector<armix::midi::FxParameterOption> nativeMidiFxParameterList(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t){return {};}
    std::optional<armix::midi::Accepted> nativeMidiFxParameterRead(const armix::midi::Target&,uint64_t,uint64_t,uint64_t){return {};}
    bool nativeMidiFxParameterWrite(const armix::midi::Target&,uint64_t,uint64_t,uint64_t,double,const std::shared_ptr<std::atomic<uint64_t>>&,uint64_t){return false;}
    bool setNativeMidiMain(uint64_t,uint64_t,uint64_t,armix::midi::Param,double){return true;}
    bool setNativeInputGain(uint64_t,uint64_t,uint64_t,float){return true;}
    bool setNativeWireSumGain(uint64_t,uint64_t,uint64_t,float){return true;}
    bool setNativeWireGain(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,float){return true;}
    bool setNativeWireEnabled(uint64_t,uint64_t,uint64_t,uint64_t,uint64_t,bool){return true;}
    bool setGlobalFxBypassed(uint64_t,uint64_t,bool){return true;}
    bool setNativeMidiFxSlot(uint64_t,uint64_t,uint64_t,size_t,uint64_t,bool){return true;}
    bool bypassNativeFxRack(uint64_t,uint64_t,uint64_t,bool){return true;}
    bool setNativeInputMix(uint64_t,uint64_t,uint64_t,float,float){return true;}
    bool setNativeBusMix(uint64_t,uint64_t,uint64_t,float,float){return true;}
    bool setNativeInputMuteSolo(uint64_t,uint64_t,uint64_t,bool,bool){return true;}
    bool setNativeBusMuteSolo(uint64_t,uint64_t,uint64_t,bool,bool){return true;}
};
void instantiate(armix::midi::NativeMidiHost& h,FakeEngine& e){
    h.tick(e,{},1,true,1);h.intent({},1);h.observe({},e);(void)h.projection();(void)h.takeAcks();
}
