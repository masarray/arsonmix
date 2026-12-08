// SPDX-License-Identifier: AGPL-3.0-only
#include "stereo_probe.h"
#include <limits>
#include <numbers>
using armix::browser_probe::StereoProbe;

int main() {
    const auto run=[](int channels,int rate,int rightHz,bool bad){
        StereoProbe meter;meter.start(channels,rate);
        std::array<float,480> l{},r{};
        const float* pcm[]={l.data(),r.data()};
        for(int block=0;block<80;++block){
            for(int n=0;n<480;++n){
                const double t=double(block*480+n)/rate;
                l[n]=float(.2*std::sin(2*std::numbers::pi*440*t));
                r[n]=float(.2*std::sin(2*std::numbers::pi*rightHz*t));
            }
            if(bad&&block==6)r[3]=std::numeric_limits<float>::quiet_NaN();
            meter.packet(pcm,480);
        }
        return meter.pass();
    };
    return run(2,48000,660,false)&&!run(2,48000,440,false)&&!run(1,48000,660,false)&&
        !run(2,44100,660,false)&&!run(2,48000,660,true)?0:1;
}
