// SPDX-License-Identifier: AGPL-3.0-only
// Compile against exact P1 or P2 include directory; identical input/compiler.
#include "NativeCore.h"
#include <bit>
#include <chrono>
#include <cstdio>
#include <vector>
using namespace arsonmix::bender;
int main(){
    using Clock=std::chrono::steady_clock;
    for(int rate:{48000,96000})for(unsigned mode:{1u,3u,5u,7u}){
        constexpr int block=128;const int n=rate*3;
        std::vector<float> input(n);double phase=0;
        for(int i=0;i<n;++i){const double t=double(i)/rate,f=180.+110.*std::sin(2.*3.141592653589793*t*.83);phase+=6.283185307179586*f/rate;
            input[i]=float((.12+.04*std::sin(t*5.))*(std::sin(phase)+.27*std::sin(phase*2)+.12*std::sin(phase*3)));}
        auto s=preset(mode);if(mode==7){s.voice.pitch=3;s.motion[1].enabled=true;s.motion[1].sequence=true;s.motion[1].steps={-.5f,.6f,-.2f,.9f};s.routes[1][2]=.2f;}
        std::uint64_t digest=14695981039346656037ull;std::vector<double> times;times.reserve(3*(n/block+1));double total=0;
        for(int repeat=0;repeat<3;++repeat){
            NativeCore c;if(!c.port.submit(s)||!c.prepare(rate,block))return 2;
            auto pcm=input;
            for(int i=0;i<n;i+=block){const auto a=Clock::now();if(!c.render(pcm.data()+i,nullptr,std::min(block,n-i)))return 3;
                const double us=std::chrono::duration<double,std::micro>(Clock::now()-a).count();times.push_back(us);total+=us;}
            for(float v:pcm){if(!std::isfinite(v))return 4;digest^=std::bit_cast<std::uint32_t>(v);digest*=1099511628211ull;}
        }
        std::sort(times.begin(),times.end());
        std::printf("%d,%u,%016llx,%.3f,%.3f,%.3f,%.3f\n",rate,mode,(unsigned long long)digest,total/times.size(),times[times.size()/2],times[(times.size()-1)*99/100],times.back());
    }return 0;
}
