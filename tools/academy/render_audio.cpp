// SPDX-License-Identifier: AGPL-3.0-only
// Offline Academy evidence: shipping DSP cores, synthetic input, no device.
#include "../../engine/builtin_fx/ChannelCompressor.h"
#include "../../engine/builtin_fx/anti_noiz/AntiNoizManualExpander.h"
#include "../../engine/builtin_fx/vocal_delay/ContinuousDelayCore.h"
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
#include <algorithm>
using namespace armix::builtin_fx;
namespace fs=std::filesystem;
constexpr int rate=16000, frames=rate*3;
using Samples=std::vector<float>;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
static void put(std::ofstream& f,unsigned n,int bytes){for(int i=0;i<bytes;++i)f.put(char((n>>(8*i))&255u));}
static void wav(const fs::path& p,const Samples& l,const Samples& r,bool stereo){
    std::ofstream f(p,std::ios::binary);const unsigned channels=stereo?2:1, bytes=frames*channels*2;
    f.write("RIFF",4);put(f,36+bytes,4);f.write("WAVEfmt ",8);put(f,16,4);
    put(f,1,2);put(f,channels,2);put(f,rate,4);put(f,rate*channels*2,4);put(f,channels*2,2);put(f,16,2);
    f.write("data",4);put(f,bytes,4);
    auto write=[&](float x){require(std::isfinite(x)&&std::abs(x)<.85f,"unsafe or nonfinite PCM");put(f,std::uint16_t(std::lround(x*32767.f)),2);};
    for(int i=0;i<frames;++i){write(l[i]);if(stereo)write(r[i]);}
    require(bool(f),"write");
}
static double rms(const Samples& x,int start,int end){
    double s=0;for(int i=start;i<end;++i)s+=double(x[i])*x[i];return std::sqrt(s/(end-start));
}
int main(int argc,char** argv){
    try{
        require(argc==3,"usage: render KEY OUTPUT_DIR");
        const std::string key=argv[1];const fs::path out=argv[2];fs::create_directories(out);
        Samples dry(frames),l(frames),r(frames);
        constexpr double pi=3.141592653589793;
        for(int i=0;i<frames;++i){
            const double t=double(i)/rate;
            double amp=0;
            if(key=="native-echo"){
                if(t>=.1&&t<.35)amp=.22*std::min({1.,(t-.1)/.01,(.35-t)/.02});
                if(t>=.8&&t<1.02)amp=.18*std::min({1.,(t-.8)/.01,(1.02-t)/.02});
            }else{
                const double phase=std::fmod(t,1.0);
                const double high=key=="native-compression"?.38:.22;
                const double low=key=="native-compression"?.055:.006;
                amp=(phase<.4?high:low)*std::min({1.,t/.015,(3.-t)/.015});
                // Smooth transitions without altering dry/processed gain.
                if(phase<.015&&t>=1.)amp=(low+(high-low)*phase/.015);
                if(phase>=.4&&phase<.415)amp=high+(low-high)*(phase-.4)/.015;
            }
            dry[i]=float(amp*(.8*std::sin(2*pi*220*t)+.2*std::sin(2*pi*440*t)));
        }
        l=r=dry;
        if(key=="native-compression"){
            ChannelCompressor core;CompressorSettings s;s.thresholdDb=-20;s.ratio=4;s.attackMs=10;s.releaseMs=120;s.kneeDb=6;
            require(core.stageUnpublished(s)&&core.prepare(rate),"compressor prepare");
            for(int i=0;i<frames;i+=128)core.processStereo(l.data()+i,r.data()+i,std::min(128,frames-i));
            require(rms(l,rate/5,rate*35/100)<.8*rms(dry,rate/5,rate*35/100),"compressor reduction");
        }else if(key=="native-expansion"){
            anti_noiz::ManualExpander core;anti_noiz::ManualExpander::Settings s;
            s.enabled=true;s.thresholdDb=-32;s.ratio=3;s.rangeDb=30;s.holdMs=50;s.attackMs=2;s.releaseMs=100;
            core.prepare(rate,1,0);core.apply(anti_noiz::ManualExpander::prepareSettings(s));
            for(int i=0;i<frames;++i)l[i]=r[i]=dry[i]*core.step(dry[i],dry[i]);
            require(rms(l,rate*75/100,rate*95/100)<.5*rms(dry,rate*75/100,rate*95/100),"expander reduction");
        }else if(key=="native-echo"){
            vocal_delay::ContinuousDelayCore core;vocal_delay::Parameters s;
            s.timeMs=400;s.feedback=.35f;s.echo=.5f;s.duck=0;s.highPassHz=0;s.lowPassHz=0;s.mode=vocal_delay::StereoMode::pingPong;
            require(core.prepare(rate,s),"delay prepare");
            for(int i=0;i<frames;i+=128)core.processStereo(l.data()+i,r.data()+i,std::min(128,frames-i));
            require(rms(l,rate*52/100,rate*74/100)+rms(r,rate*52/100,rate*74/100)>.001,"delay tail");
        }else throw std::runtime_error("unknown example");
        require(l!=dry||r!=dry,"no processing");
        wav(out/(key+"-dry.wav"),dry,dry,key=="native-echo");
        wav(out/(key+"-wet.wav"),l,r,key=="native-echo");
        std::cout<<"ACADEMY_NATIVE_PCM_PASS "<<key<<" "<<rate<<" "<<frames<<"\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
