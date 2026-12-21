// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyLiveRenderer.h"
#include <fstream>
#include <iomanip>
#include <memory>
#include <iostream>
#include <vector>
using namespace arsonmix::harmony_v2;
int main(int argc,char** argv){
 if(argc!=7 && argc!=8)return 2;
 const int voices=argc==8?std::stoi(argv[7]):3;
 if(voices!=1&&voices!=3)return 2;
 const double rate=std::stod(argv[2]);const int key=std::stoi(argv[3]);
 auto process=std::make_unique<HarmonyLiveRenderer>();
 if(!process->prepare(rate)||process->latencySamples()!=0)return 3;
 Controls c;c.mode=Mode::harmony;c.key=key;c.scale=std::stoi(argv[6])?Scale::naturalMinor:Scale::major;c.mix=.50f;c.voices=unsigned(voices);
 if(!process->setControls(c)) return 3;
 std::ifstream f(argv[1],std::ios::binary|std::ios::ate);
 if(!f||f.tellg()<=0||f.tellg()>8*1024*1024)return 4;
 auto n=std::size_t(f.tellg())/sizeof(float);
 std::vector<float> d(n),left(n),right(n);
 f.seekg(0);f.read(reinterpret_cast<char*>(d.data()),n*sizeof(float));if(!f)return 4;
 left=d;right=d;std::ofstream report(argv[5]);report<<"sample,f0,anchor,high,mid,low\n";
 for(std::size_t i=0;i<n;i+=128){
  process->process(left.data()+i,right.data()+i,int(std::min<std::size_t>(128,n-i)));
  auto ratios=process->voiceRatios();float hz=process->trackedHz();
  report<<i<<','<<hz<<','<<process->musicalAnchor();for(float r:ratios)report<<','<<r*hz;report<<'\n';
 }
 std::ofstream w(argv[4],std::ios::binary);for(std::size_t i=0;i<n;++i){
   float lr[2]{left[i],right[i]};if(!std::isfinite(lr[0])||!std::isfinite(lr[1]))return 5;w.write(reinterpret_cast<const char*>(lr),sizeof(lr));
 }return !w||!report;
}
