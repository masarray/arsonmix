// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/optic/OpticCore.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>
#include <string_view>
using namespace arsonmix::optic;
int main(){
 assert(presets.size()==18);assert(presets[0].sound.character==Character::banana);
 for(size_t i=0;i<presets.size();++i){assert(valid(presets[i].sound));for(size_t j=0;j<i;++j)assert(std::string_view(presets[i].id)!=presets[j].id);}
 Settings s=presets[0].sound;s.mix=.37f;s.outputDb=-6;Surprise surprise;assert(surprise.begin(s));auto t=s;
 for(int i=0;i<100;++i){assert(surprise.next(t,true));assert(t.character==s.character&&t.mix==s.mix&&t.outputDb==s.outputDb);}
 assert(surprise.discard(t)&&t.character==s.character&&t.effect==s.effect&&t.space==s.space);
 auto core=std::make_unique<Core>();assert(!core->prepare(0));
 for(double rate:{44100.,48000.,96000.,192000.}){
  assert(core->prepare(rate));assert(core->latencySamples()==int(std::lround(rate*.04)));
  for(const auto& p:presets){
   assert(core->setSettings(p.sound));
   std::vector<float> l(4096),r(4096);
   for(size_t i=0;i<l.size();++i)l[i]=r[i]=.2f*std::sin(6.283185307179586*180*i/rate);
   core->process(l.data(),r.data(),int(l.size()));
   for(size_t i=0;i<l.size();++i)assert(std::isfinite(l[i])&&std::isfinite(r[i])&&std::abs(l[i])<8&&std::abs(r[i])<8);
  }
 }
 assert(core->prepare(48000));Settings dry{};dry.mix=0;assert(core->setSettings(dry));
 // Allow control ramp to settle; check exact fixed-delay dry impulse.
 std::vector<float> l(8192),r(8192);core->process(l.data(),r.data(),8192);
 l[0]=.25f;r[0]=-.125f;core->process(l.data(),r.data(),8192);
 for(int i=0;i<8192;++i){assert(std::abs(l[i]-(i==1920?.25f:0.f))<1e-5f);assert(std::abs(r[i]-(i==1920?-.125f:0.f))<1e-5f);}
 std::cout<<"OPTIC candidate smoke passed (not acoustic admission)\n";
}
