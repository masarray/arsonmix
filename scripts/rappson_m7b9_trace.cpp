// SPDX-License-Identifier: AGPL-3.0-only
#include "../tools/rappson/dsp/Engine.h"
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>
#include <iomanip>
using namespace rappson;using namespace rappson::dsp;
template<class E> int run(double rate,int block,unsigned input,unsigned mask,float humanize,const char* src,const char* dst,const char* trace){
    auto e=std::make_unique<E>();if(!e->prepare(rate,LatencyMode::balanced32,QualityMode::advanced))return 2;
    PreviewPort p;p.write(Param::scale,2);p.write(Param::input,input);p.write(Param::fxOn,0);p.write(Param::play,0);p.write(Param::tune,1);p.write(Param::formant,1);p.write(Param::retune,3);p.write(Param::humanize,humanize);
    auto s=p.capture();for(unsigned i=0;i<12;++i)s[index(offset(Param::note0,i))]=float((mask>>i)&1u);
    if(!e->trySetParameters(s))return 2;
    std::ifstream in(src,std::ios::binary|std::ios::ate);if(!in)return 2;const auto bytes=static_cast<std::streamoff>(in.tellg());if(bytes<=0||bytes%4||bytes>100000000)return 2;
    const auto lat=e->latencySamples();std::vector<float>x(static_cast<std::size_t>(bytes)/4+lat);in.seekg(0);if(!in.read(reinterpret_cast<char*>(x.data()),bytes))return 2;
    std::ofstream tr(trace);tr<<"sample,hz,confidence,target,cents,voiced,limited\n"<<std::setprecision(9);
    const unsigned hop=std::max(1u,static_cast<unsigned>(std::lround(rate*.001)));
    for(std::size_t at=0;at<x.size();){auto n=std::min({std::size_t(block),x.size()-at,std::size_t(hop-at%hop)});e->processPrepared(x.data()+at,nullptr,int(n));at+=n;
        if(at%hop==0&&at>lat){const auto t=e->telemetry();tr<<at-lat-1<<','<<t.inputHz<<','<<t.confidence<<','<<t.targetNote<<','<<t.correctionCents<<','<<t.voiced<<','<<t.limited<<'\n';}}
    for(float v:x)if(!std::isfinite(v))return 3;
    std::ofstream out(dst,std::ios::binary);return out.write(reinterpret_cast<const char*>(x.data()+lat),bytes)&&tr?0:2;
}
int main(int argc,char**argv){if(argc!=9&&argc!=10)return 2;try{const double rate=std::stod(argv[1]);const int block=std::stoi(argv[2]);const unsigned input=std::stoul(argv[3]),mask=std::stoul(argv[4]);const float h=std::stof(argv[5]);if(!std::isfinite(rate)||rate<32000||rate>192000||block<1||block>8192||input>4||!mask||mask>4095||!std::isfinite(h)||h<0||h>100)return 2;const std::string mode=argc==10?argv[9]:"base";
    if(mode=="harmonic")return run<HarmonicFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    if(mode=="epoch")return run<EpochFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    if(mode=="combined")return run<HarmonicEpochFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    if(mode=="centred")return run<CentredAccuracyFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    if(mode=="spectral")return run<SpectralAccuracyFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    if(mode=="phase")return run<PhaseAccuracyFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    if(mode=="prior")return run<HarmonicResolvedFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    if(mode=="compact")return run<CompactAccuracyFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    if(mode=="continuous")return run<ContinuousAccuracyFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    if(mode=="overlap")return run<OverlapAccuracyFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    if(mode=="centre")return run<CentreAccuracyFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    if(mode=="accuracy")return run<AccuracyFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    if(mode=="base")return run<M7BFocusedEngine>(rate,block,input,mask,h,argv[6],argv[7],argv[8]);
    return 2;}catch(...){return 2;}}
