// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/enhancer/Core.h"
#include "../../engine/builtin_fx/enhancer/Presets.h"
#include <fstream>
#include <vector>
#include <iostream>
#include <cstdint>
#include <cstring>
using namespace armix::builtin_fx::enhancer;
// Offline-only raw f32le stereo renderer. ffmpeg handles input codec/resampling.
// Explicit maximum 10 minutes at 48 kHz; no normalization, clipping or dithering.
int main(int argc,char**argv){
 if(argc==2&&std::string_view(argv[1])=="--manifest"){
  std::cout<<"{\"presets\":[";bool first=true;
  for(const auto& x:presets){if(!first)std::cout<<',';first=false;const auto p=x.params;
   std::cout<<"{\"id\":\""<<x.id<<"\",\"name\":\""<<x.name<<"\",\"params\":{\"amount\":"<<p.amount<<",\"bass\":"<<p.bass<<",\"body\":"<<p.body<<",\"detail\":"<<p.detail<<",\"width\":"<<p.width<<",\"trimDb\":"<<p.trimDb<<",\"smart\":"<<(p.smart?"true":"false")<<"}}";
  }std::cout<<"]}\n";return 0;
 }
 if(argc!=4){std::cerr<<"usage: enhancer_render input.f32 output.f32 preset-id\n";return 2;}
 const Preset* p=nullptr;for(const auto& x:presets)if(x.id==argv[3])p=&x;
 if(!p)return 2;
 if(std::string_view(argv[1])==argv[2])return 2;
 std::ifstream in(argv[1],std::ios::binary|std::ios::ate);if(!in)return 3;
 const auto bytes=in.tellg();if(bytes<=0||bytes%8!=0||bytes>std::streamoff(48000)*600*8)return 3;in.seekg(0);
 std::ofstream out(argv[2],std::ios::binary);if(!out)return 4;
 Core c;if(!c.prepare(48000,2,p->params))return 5;
 std::array<float,512> inter{};std::array<float,256> l{},r{};
 while(in){in.read(reinterpret_cast<char*>(inter.data()),sizeof(inter));auto count=in.gcount()/8;
  if(!count)break;
  for(std::streamsize i=0;i<count;++i){l[i]=inter[2*i];r[i]=inter[2*i+1];}
  if(!c.process(l.data(),r.data(),static_cast<std::size_t>(count)))return 5;
  for(std::streamsize i=0;i<count;++i){inter[2*i]=l[i];inter[2*i+1]=r[i];}
  out.write(reinterpret_cast<const char*>(inter.data()),count*8);if(!out)return 4;
 }return in.eof()?0:3;
}
