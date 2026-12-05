// SPDX-License-Identifier: AGPL-3.0-only
#include "dsp/Engine.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <chrono>
#include <string>
using namespace rappson;
using namespace rappson::dsp;
template<class E> int render(double rate,int block,float humanize,std::vector<float>& x,const char* output){
    auto e=std::make_unique<E>();if(!e->prepare(rate,LatencyMode::balanced32,QualityMode::advanced))return 2;
    PreviewPort p;p.write(Param::scale,2);p.write(Param::input,3);p.write(Param::fxOn,0);p.write(Param::play,0);
    p.write(Param::tune,1);p.write(Param::formant,1);p.write(Param::retune,3);p.write(Param::humanize,humanize);
    if(!e->trySetParameters(p.capture()))return 2;
    const auto latency=e->latencySamples();const auto sourceFrames=x.size();
    x.resize(sourceFrames+latency,0.f);
    // Identical sample-indexed telemetry cadence independent of requested block.
    const unsigned hop=std::max(1u,static_cast<unsigned>(std::lround(rate*.001)));
    unsigned voiced=0,changes=0,limited=0;int prev=-1;double cpu=0;
    for(std::size_t at=0;at<x.size();){
        const auto n=std::min({static_cast<std::size_t>(block),x.size()-at,static_cast<std::size_t>(hop-at%hop)});
        const auto begin=std::chrono::steady_clock::now();
        e->processPrepared(x.data()+at,nullptr,static_cast<int>(n));
        cpu+=std::chrono::duration<double>(std::chrono::steady_clock::now()-begin).count();at+=n;
        if(at%hop==0){
            const auto t=e->telemetry();
            if(t.voiced){++voiced;limited+=t.limited?1u:0u;if(prev>=0&&prev!=t.targetNote)++changes;prev=t.targetNote;}
            else prev=-1;
        }
    }
    double power=0;float peak=0;
    for(float v:x){if(!std::isfinite(v)||std::abs(v)>8.f)return 3;power+=static_cast<double>(v)*v;peak=std::max(peak,std::abs(v));}
    std::ofstream out(output,std::ios::binary);
    if(!out.write(reinterpret_cast<const char*>(x.data()),static_cast<std::streamsize>(x.size()*sizeof(float))))return 2;
    std::cout<<"latency="<<latency<<" frames="<<x.size()<<" voiced_ticks="<<voiced<<" switches="<<changes<<" limited_ticks="<<limited<<" rms="<<std::sqrt(power/x.size())<<" peak="<<peak<<" storage="<<e->preparedStorageBytes()<<" realtime_fraction="<<cpu*rate/x.size()<<'\n';
    return 0;
}
int main(int argc,char** argv){
    if(argc!=7)return 2;
    try{
        const std::string variant=argv[1];const double rate=std::stod(argv[2]);const int block=std::stoi(argv[3]);const float humanize=std::stof(argv[4]);
        if(!std::isfinite(rate)||rate<32000||rate>192000||block<1||block>8192||!std::isfinite(humanize)||humanize<0||humanize>100)return 2;
        std::ifstream in(argv[5],std::ios::binary|std::ios::ate);if(!in)return 2;
        const auto bytes=static_cast<std::streamoff>(in.tellg());if(bytes<=0||bytes%4||bytes>100000000)return 2;
        std::vector<float> x(static_cast<std::size_t>(bytes)/4);in.seekg(0);if(!in.read(reinterpret_cast<char*>(x.data()),bytes))return 2;
        if(variant=="baseline")return render<FocusedEngine>(rate,block,humanize,x,argv[6]);
        if(variant=="candidate")return render<MusicalFocusedEngine>(rate,block,humanize,x,argv[6]);
        if(variant=="transition")return render<TransitionFocusedEngine>(rate,block,humanize,x,argv[6]);
        if(variant=="expressive")return render<ExpressiveFocusedEngine>(rate,block,humanize,x,argv[6]);
        if(variant=="high")return render<HighRegisterFocusedEngine>(rate,block,humanize,x,argv[6]);
        if(variant=="timed")return render<TimedFocusedEngine>(rate,block,humanize,x,argv[6]);
        if(variant=="m7a")return render<M7AFocusedEngine>(rate,block,humanize,x,argv[6]);
        if(variant=="articulation")return render<ArticulationFocusedEngine>(rate,block,humanize,x,argv[6]);
        if(variant=="m7b")return render<M7BFocusedEngine>(rate,block,humanize,x,argv[6]);
        if(variant=="dilated")return render<PhaseDilatedFocusedEngine>(rate,block,humanize,x,argv[6]);
        if(variant=="periodic")return render<PeriodicTransientFocusedEngine>(rate,block,humanize,x,argv[6]);
        if(variant=="natural")return render<NaturalFocusedEngine>(rate,block,humanize,x,argv[6]);
        return 2;
    }catch(const std::exception& ex){std::cerr<<ex.what()<<'\n';return 2;}
}
