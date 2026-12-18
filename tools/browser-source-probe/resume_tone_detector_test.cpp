// SPDX-License-Identifier: AGPL-3.0-only
#include "resume_tone_detector.h"
#include <limits>

int main(){
    for(const unsigned rate:{44100u,48000u,96000u}){
        armix::browser::probe::ResumeToneDetector detector(rate);
        const auto n=rate/100;
        for(unsigned i=0;i<n*4;++i)
            if(detector.push(0.f)||detector.push(std::numeric_limits<float>::quiet_NaN()))return 1;
        unsigned other=0;
        for(unsigned i=0;i<n*5;++i)
            other+=detector.push(.16f*std::sin(2*std::numbers::pi*900*i/rate));
        if(other!=0)return 2;
        unsigned test=0;
        for(unsigned i=0;i<n*5;++i)
            test+=detector.push(std::sin(2*std::numbers::pi*500*i/rate)>=0?.16f:-.16f);
        if(test!=5)return 3;
        // Reset between trials discards a partly collected frame window.
        detector.push(.16f);
        detector.reset();
        for(unsigned i=0;i<n-1;++i)
            if(detector.push(.18f*std::sin(2*std::numbers::pi*500*i/rate)))return 4;
        if(!detector.push(.18f*std::sin(2*std::numbers::pi*500*(n-1)/rate)))return 5;
    }
}
