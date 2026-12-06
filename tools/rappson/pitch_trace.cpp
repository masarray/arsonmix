// SPDX-License-Identifier: AGPL-3.0-only
#include "dsp/PitchTracker.h"
#include <fstream>
#include <iostream>
#include <iomanip>
#include <string>
#include <vector>
int main(int argc,char** argv){
    if(argc!=5)return 2;
    try{
        const double rate=std::stod(argv[1]);const std::string profile=argv[2],quality=argv[3];
        if(rate!=48000.||(quality!="legacy"&&quality!="advanced"))return 2;
        using P=rappson::dsp::PitchTracker;P tracker;
        const auto mode=profile=="fast12"?P::Analysis::fastHigh:profile=="live20"?P::Analysis::live:P::Analysis::balanced;
        if(profile!="fast12"&&profile!="live20"&&profile!="balanced32")return 2;
        const unsigned delay=profile=="fast12"?576:profile=="live20"?960:1536;
        tracker.prepare(rate,mode,quality=="advanced");
        std::ifstream f(argv[4],std::ios::binary|std::ios::ate);
        if(!f)return 2;
        const auto bytes=static_cast<std::streamoff>(f.tellg());
        if(bytes<=0||bytes%4||bytes>48000*4*60)return 2;
        std::vector<float> x(static_cast<std::size_t>(bytes)/4);
        f.seekg(0);if(!f.read(reinterpret_cast<char*>(x.data()),bytes))return 2;
        std::cout<<"source_ms,hz,confidence,observation_age_ms\n"<<std::setprecision(8);
        for(std::size_t i=0;i<x.size()+delay;++i){
            tracker.push(i<x.size()?x[i]:0.f,i,3);
            if(i>=delay&&(i-delay)%48==0){
                const auto o=tracker.at(static_cast<double>(i-delay));
                std::cout<<(i-delay)/48<<','<<o.hz<<','<<o.confidence<<','<<(static_cast<double>(i-delay)-o.at)/48.<<'\n';
            }
        }
        return 0;
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 2;}
}
