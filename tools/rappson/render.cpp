// SPDX-License-Identifier: AGPL-3.0-only
#include "dsp/Engine.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <chrono>

using namespace rappson;
using namespace rappson::dsp;
int main(int argc,char** argv){
    if(argc!=6&&argc!=7&&argc!=8){std::cerr<<"usage: renderer rate block mode input.f32 output.f32 [balanced32|live20|fast12|creative48]\n";return 2;}
    try{
        const double rate=std::stod(argv[1]);const int block=std::stoi(argv[2]);const std::string mode=argv[3];
        if(block<1||block>8192)return 2;
        std::ifstream in(argv[4],std::ios::binary|std::ios::ate);
        if(!in)return 2;
        const auto bytes=static_cast<std::streamoff>(in.tellg());
        if(bytes<=0||bytes%sizeof(float)||bytes>100000000)return 2;
        std::vector<float> x(static_cast<std::size_t>(bytes)/sizeof(float));
        in.seekg(0);if(!in.read(reinterpret_cast<char*>(x.data()),bytes))return 2;
        const std::string profile=argc>=7?argv[6]:"balanced32";
        const std::string quality=argc==8?argv[7]:"legacy";
        if(quality!="legacy"&&quality!="advanced")return 2;
        auto latency=Engine::LatencyMode::balanced32;
        if(profile=="live20")latency=Engine::LatencyMode::live20;
        else if(profile=="fast12")latency=Engine::LatencyMode::fast12;
        else if(profile=="creative48")latency=Engine::LatencyMode::creative48;
        else if(profile!="balanced32")return 2;
        auto e=std::make_unique<Engine>();if(!e->prepare(rate,latency,quality=="advanced"?Engine::QualityMode::advanced:Engine::QualityMode::legacy))return 2;
        PreviewPort p;p.write(Param::scale,2);p.write(Param::input,3);p.write(Param::fxOn,0);p.write(Param::tune,0);p.write(Param::play,0);
        if(mode=="dry")p.write(Param::bypass,1);
        else if(mode=="tune"){p.write(Param::tune,1);p.write(Param::retune,0);p.write(Param::humanize,0);}
        else if(mode=="creative"){
            p.write(Param::fxOn,1);
            for(unsigned i=0;i<7;++i)p.write(offset(Param::fx0,i),i==0?1.f:0.f);
            p.write(Param::fxX0,7);
        }else if(mode=="throat50"||mode=="throat150"){
            p.write(Param::fxOn,1);p.write(Param::formant,1);
            for(unsigned i=0;i<7;++i)p.write(offset(Param::fx0,i),i==0?1.f:0.f);
            p.write(Param::fxX0,0);p.write(Param::fxY0,mode=="throat50"?50.f:150.f);
        }else if(mode=="chain"){
            p.write(Param::fxOn,1);p.write(Param::tune,1);p.write(Param::retune,3);
            p.write(Param::fx0,0);p.write(Param::fx1,1);p.write(Param::fx2,1);
            p.write(Param::fxX4,90);p.write(Param::fxX5,125);p.write(Param::mix2,20);p.write(Param::mix3,0);
        }else if(mode=="motion"){
            p.write(Param::play,1);p.write(Param::trigger,0);p.write(Param::scaleLock,0);p.write(Param::rate,2);
            p.write(Param::step0,0);p.write(Param::step1,7);p.write(Param::step2,0);p.write(Param::step3,12);
        }else return 2;
        e->setParameters(p.capture());
        x.resize(x.size()+e->latencySamples(),0.f);
        std::uint64_t voiced=0,limited=0;double sum=0,peak=0,delta=0;float previous=0;
        const auto start=std::chrono::steady_clock::now();
        for(std::size_t at=0;at<x.size();at+=static_cast<unsigned>(block)){
            const auto n=std::min<std::size_t>(static_cast<unsigned>(block),x.size()-at);
            e->processPrepared(x.data()+at,nullptr,static_cast<int>(n));
            const auto& t=e->telemetry();voiced+=t.voiced?n:0;limited+=t.limited?n:0;
            for(std::size_t i=at;i<at+n;++i){
                const auto v=x[i];if(!std::isfinite(v)||std::abs(v)>8.f)return 3;
                sum+=static_cast<double>(v)*v;peak=std::max(peak,static_cast<double>(std::abs(v)));
                delta=std::max(delta,static_cast<double>(std::abs(v-previous)));previous=v;
            }
        }
        const auto seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        std::ofstream out(argv[5],std::ios::binary);
        if(!out.write(reinterpret_cast<const char*>(x.data()),static_cast<std::streamsize>(x.size()*sizeof(float))))return 2;
        std::cout<<"latency="<<e->latencySamples()<<" frames="<<x.size()<<" voiced="<<voiced<<" limited="<<limited
                 <<" peak="<<peak<<" rms="<<std::sqrt(sum/x.size())<<" max_delta="<<delta
                 <<" realtime_fraction="<<seconds*rate/x.size()<<std::endl;
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 2;}
}
