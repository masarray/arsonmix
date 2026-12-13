// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "MidiRuntime.h"
#include <limits>
#include <string>
namespace armix::midi {
struct ActionOption {Param param;uint64_t id=0;std::string label;ShowIdentity show{};};
struct FxParameterOption {FxIdentity identity;std::string label;bool toggle=false;};
// Read-only accepted scalar, not another audio state or graph owner.
struct MixerScalar {
    uint64_t epoch=0,graph=0,roster=0;
    float gain=1,pan=0;
    bool bus=false,mute=false,solo=false;
    bool rackBypassAvailable=false,rackBypassed=false;
    bool fxBypassAvailable=false,fxBypassed=false;
    size_t fxSlot=0;
    bool trimAvailable=false,sumAvailable=false,sendAvailable=false,sendOn=false;
    float trim=1,sum=1,sendLevel=1;
    bool mainHost=false;
};
// Same normalized physical travel as approved console FADER_TAPER.
// Native bus +12 dB is outside the approved physical +10 dB fader;
// do not rewrite it on pickup: an equal-position write is a no-op.
inline constexpr std::array<double,9> faderDb{-60,-48,-36,-24,-12,-6,0,6,10};
inline constexpr std::array<double,9> faderTravel{0,.15,.27,.39,.54,.65,.77,.92,1};
inline double travelFromGain(double gain) noexcept {
    const double db=gain>0?std::clamp(20*std::log10(gain),-60.,10.):-60.;
    for(size_t i=1;i<faderDb.size();++i)if(db<=faderDb[i])
        return faderTravel[i-1]+(db-faderDb[i-1])*(faderTravel[i]-faderTravel[i-1])/(faderDb[i]-faderDb[i-1]);
    return 1.;
}
inline float gainFromTravel(double x) noexcept {
    if(x<=0)return 0;
    x=std::clamp(x,0.,1.);
    for(size_t i=1;i<faderTravel.size();++i)if(x<=faderTravel[i]){
        const auto db=faderDb[i-1]+(x-faderTravel[i-1])*(faderDb[i]-faderDb[i-1])/(faderTravel[i]-faderTravel[i-1]);
        return static_cast<float>(std::pow(10.,db/20.));
    }
    return static_cast<float>(std::pow(10.,.5));
}
inline double dbTravel(double gain,double lo,double hi)noexcept{
    const auto db=gain>0?std::clamp(20*std::log10(gain),lo,hi):lo;return (db-lo)/(hi-lo);
}
inline float dbGain(double x,double lo,double hi,bool zero)noexcept{
    if(zero&&x<=0)return 0;
    return static_cast<float>(std::pow(10.,(lo+(hi-lo)*x)/20.));
}
inline double normalized(MixerScalar s,Param p) noexcept {
    if(s.mainHost&&p!=Param::fader&&p!=Param::mute)return std::numeric_limits<double>::quiet_NaN();
    switch(p){case Param::fader:return travelFromGain(s.gain);case Param::pan:return (s.pan+1.)*.5;
        case Param::mute:return s.mute?1.:0.;case Param::solo:return s.solo?1.:0.;
        case Param::fxRackBypass:return s.rackBypassAvailable?(s.rackBypassed?1.:0.):std::numeric_limits<double>::quiet_NaN();
        case Param::fxSlotBypass:case Param::globalFxBypass:return s.fxBypassAvailable?(s.fxBypassed?1.:0.):std::numeric_limits<double>::quiet_NaN();
        case Param::inputTrim:return s.trimAvailable?dbTravel(s.trim,-24,24):std::numeric_limits<double>::quiet_NaN();
        case Param::wireSum:return s.sumAvailable?dbTravel(s.sum,-60,6):std::numeric_limits<double>::quiet_NaN();
        case Param::sendGain:return s.sendAvailable?dbTravel(s.sendLevel,-60,6):std::numeric_limits<double>::quiet_NaN();
        case Param::sendEnabled:return s.sendAvailable?(s.sendOn?1.:0.):std::numeric_limits<double>::quiet_NaN();
        case Param::soundPadTrigger:case Param::playerPlay:case Param::playerPause:case Param::playerStop:case Param::playerNext:case Param::panic:case Param::streamArm:case Param::streamDisarm:case Param::showRecall:case Param::pflToggle:
        case Param::fxParameter:case Param::fxParameterToggle:return std::numeric_limits<double>::quiet_NaN();}
    return 0;
}
inline double rawScalar(MixerScalar s,Param p) noexcept {
    return p==Param::fader?s.gain:p==Param::pan?s.pan:p==Param::inputTrim&&s.trimAvailable?s.trim:p==Param::wireSum&&s.sumAvailable?s.sum:p==Param::sendGain&&s.sendAvailable?s.sendLevel:normalized(s,p);
}
// This is the same accepted typed engine setter used by the native GUI
// dispatcher. No graph rebuild, device open, output arm or plugin call.
template<class Engine> bool applyScalar(Engine& e,Target t,MixerScalar s,double x){
    if(!std::isfinite(x)||x<0||x>1)return false;
    if(t.param==Param::fxRackBypass&&!s.rackBypassAvailable)return false;
    if((t.param==Param::fxSlotBypass||t.param==Param::globalFxBypass)&&!s.fxBypassAvailable)return false;
    const auto current=normalized(s,t.param);if(!std::isfinite(current))return false;
    if(std::abs(current-x)<1e-7)return true;
    using Id=typename Engine::MidiChannelId;
    const Id id{t.channel};
    if(s.mainHost)return e.setNativeMidiMain(s.epoch,s.graph,id,t.param,x);
    if(t.param==Param::fxRackBypass)return e.bypassNativeFxRack(s.epoch,s.graph,id,x>=.5);
    if(t.param==Param::globalFxBypass)return e.setGlobalFxBypassed(s.epoch,s.graph,x>=.5);
    if(t.param==Param::fxSlotBypass)return e.setNativeMidiFxSlot(s.epoch,s.graph,id,s.fxSlot,t.insert,x>=.5);
    if(t.param==Param::inputTrim)return e.setNativeInputGain(s.epoch,s.graph,id,dbGain(x,-24,24,false));
    if(t.param==Param::wireSum)return e.setNativeWireSumGain(s.epoch,s.graph,id,dbGain(x,-60,6,true));
    if(t.param==Param::sendGain)return e.setNativeWireGain(s.epoch,s.graph,s.roster,id,t.edge,dbGain(x,-60,6,true));
    if(t.param==Param::sendEnabled)return e.setNativeWireEnabled(s.epoch,s.graph,s.roster,id,t.edge,x>=.5);
    if(binary(t.param)){
        const bool mute=t.param==Param::mute?x>=.5:s.mute;
        const bool solo=t.param==Param::solo?x>=.5:s.solo;
        return s.bus?e.setNativeBusMuteSolo(s.epoch,s.graph,id,mute,solo):
                     e.setNativeInputMuteSolo(s.epoch,s.graph,id,mute,solo);
    }
    const float gain=t.param==Param::fader?gainFromTravel(x):s.gain;
    const float pan=t.param==Param::pan?static_cast<float>(x*2-1):s.pan;
    return s.bus?e.setNativeBusMix(s.epoch,s.graph,id,gain,pan):
                 e.setNativeInputMix(s.epoch,s.graph,id,gain,pan);
}
} // namespace armix::midi
