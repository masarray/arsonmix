// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/optic/OpticNativeCore.h"
#include <cassert>
#include <iostream>
#include <vector>
using namespace arsonmix::optic;
int main(){
 NativePort port;
 for(std::size_t i=0;i<presets.size();++i){assert(port.recall(i));auto state=port.encode();NativePort other;assert(other.decode(state.data(),state.size()));assert(encodeWords(other.requested())==encodeWords(fieldPreset(i)));}
 auto state=port.encode();auto bad=state;bad[3]=2;assert(!port.decode(bad.data(),bad.size()));assert(port.encode()==state);
 bad=state;bad[4]=255;assert(!port.decode(bad.data(),bad.size()));assert(port.encode()==state);
 bad=state;bad[40]=0;bad[41]=0;bad[42]=128;bad[43]=127;assert(!port.decode(bad.data(),bad.size()));assert(port.encode()==state);
 assert(!port.decode(state.data(),state.size()-1));assert(!port.recall(presets.size()));
 for(double rate:{32000.,44100.,48000.,96000.,192000.}){
  auto native=std::make_unique<NativeCore>();auto core=std::make_unique<Core>();
  assert(native->port.recall(12));assert(native->prepare(rate,251)&&core->prepare(rate));assert(core->setSettings(fieldPreset(12)));assert(native->quiescent());assert(native->latency()==core->latencySamples());assert(native->latency()==int(std::lround(rate*.032)));
  std::vector<float> l(8192),r(8192),x,y;for(std::size_t i=0;i<l.size();++i){l[i]=float(.2*std::sin(i*.031)+.06*std::sin(i*.42));r[i]=-.7f*l[i];}x=l;y=r;
  for(std::size_t at=0;at<l.size();){int n=int(std::min<std::size_t>(251,l.size()-at));assert(native->render(l.data()+at,r.data()+at,n));core->process(x.data()+at,y.data()+at,n);at+=n;}assert(l==x&&r==y);
  assert(native->port.recall(0));assert(!native->quiescent());native->consume();assert(native->quiescent());assert(native->render(l.data(),nullptr,127));
  auto s=native->port.requested();s.mix=0;s.outputDb=0;assert(native->port.submit(s));native->consume();assert(native->quiescent());
  for(int k=0;k<16;++k)assert(native->render(l.data(),r.data(),127));
  for(float f:l)assert(std::isfinite(f));
  native->release();assert(!native->ready());assert(!native->render(l.data(),r.data(),127));
  std::cout<<"native port, state, exact stereo PCM, mono, recall, latency "<<rate<<" PASS\n";
 }
}
