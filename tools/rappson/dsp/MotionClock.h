// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../ParameterPort.h"
#include <cstdint>
namespace rappson::dsp {
inline int nearestNote(float midi,unsigned mask) noexcept {
    if(!mask)mask=0xfff;
    const int center=static_cast<int>(std::floor(midi+.5f));
    int best=center;float distance=100.f;
    for(int n=center-12;n<=center+12;++n){
        const auto pitch=static_cast<unsigned>((n%12+12)%12);
        const float d=std::abs(midi-static_cast<float>(n));
        if((mask&(1u<<pitch))&&d<distance){distance=d;best=n;}
    }
    return best;
}
class MotionClock final {
public:
    void prepare(double rate) noexcept {rate_=rate;reset();}
    void reset() noexcept {phase_=0;step_=0;running_=false;previousPlay_=previousVoiced_=false;mode_=3;}
    void update(bool play,unsigned mode,bool voiced,bool midiTrigger) noexcept {
        if(mode_!=mode){running_=false;previousPlay_=false;previousVoiced_=false;mode_=mode;}
        if(!play){running_=false;phase_=0;step_=0;}
        else if((mode==0&&voiced&&(!previousVoiced_||!previousPlay_))||(mode==1&&midiTrigger)||(mode==2&&!previousPlay_)){
            phase_=0;step_=0;running_=true;
        }
        if(mode==0&&!voiced){running_=false;phase_=0;step_=0;}
        previousPlay_=play;previousVoiced_=voiced;
    }
    struct Position {unsigned step=0;bool active=false;};
    Position tick(double bpm,unsigned rate,float gate,bool loop) noexcept {
        const auto result=Position{step_,running_&&phase_<gate};
        if(running_){
            constexpr double beats[]{2.,1.,.5,.25,.125};
            phase_+=std::clamp(bpm,30.,300.)/(60.*rate_*beats[std::min(rate,4u)]);
            if(phase_>=1.-1.e-10){phase_=std::max(0.,phase_-1.);if(step_==7){if(loop)step_=0;else running_=false;}else ++step_;}
        }
        return result;
    }
private:
    double rate_=48000,phase_=0;unsigned step_=0,mode_=3;bool running_=false,previousPlay_=false,previousVoiced_=false;
};
}
