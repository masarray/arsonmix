// SPDX-License-Identifier: AGPL-3.0-only
// Render-owner allocation counter. Only normal C++ new/delete are instrumented;
// no claim about arbitrary system allocator hooks or other threads.
#include "../engine/builtin_fx/optic/OpticCore.h"
#include "../engine/builtin_fx/optic/OpticLiquidLight.h"
#include <cstdlib>
#include <new>
#include <array>
#include <atomic>
#include <cassert>
#include <cmath>
#include <iostream>
#include <memory>
#if defined(_MSC_VER)
#define OPTIC_NOINLINE __declspec(noinline)
#else
#define OPTIC_NOINLINE __attribute__((noinline))
#endif
static std::atomic<unsigned> calls{0},frees{0};
static bool measure=false;
OPTIC_NOINLINE void* operator new(std::size_t n){
 if(measure)++calls;
 if(void* p=std::malloc(n?n:1))return p;
 throw std::bad_alloc();
}
OPTIC_NOINLINE void* operator new[](std::size_t n){return ::operator new(n);}
OPTIC_NOINLINE void operator delete(void* p)noexcept{if(measure&&p)++frees;std::free(p);}
OPTIC_NOINLINE void operator delete[](void* p)noexcept{::operator delete(p);}
OPTIC_NOINLINE void operator delete(void* p,std::size_t)noexcept{::operator delete(p);}
OPTIC_NOINLINE void operator delete[](void* p,std::size_t)noexcept{::operator delete(p);}
int main(){
 using namespace arsonmix::optic;
 auto core=std::make_unique<Core>();
 for(double rate:{32000.,44100.,48000.,96000.,192000.,48000.}){
  assert(core->prepare(rate));
  const auto bytes=core->storageBytes();const int delay=core->latencySamples();
  std::array<float,257> l{},r{};
  visual::Capture capture;capture.prepare(rate);capture.enable(true);
  calls=0;frees=0;measure=true;
  for(int b=0;b<1800;++b){
   if(b%29==0){auto p=presets[unsigned(b/29)%presets.size()].sound;p.characterAmount=float(b%11)/10.f;p.mix=float(b%7)/6.f;assert(core->setSettings(p));}
   const int n=1+(b*37)%257;
   for(int i=0;i<n;++i){l[i]=b%60<45?float(.25*std::sin(6.283185307179586*173*(b*257+i)/rate)):0.f;r[i]=-.7f*l[i];}
   const auto epoch=capture.token();
   capture.begin(epoch,l.data(),r.data(),n);
   core->process(l.data(),r.data(),n);
   capture.end(epoch,l.data(),r.data(),n);
   visual::Frame frame;(void)capture.read(frame);
   assert(!core->faulted()&&core->latencySamples()==delay&&core->storageBytes()==bytes);
   for(int i=0;i<n;++i)assert(std::isfinite(l[i])&&std::isfinite(r[i]));
  }
  measure=false;
  std::cout<<"rt_alloc "<<rate<<" bytes="<<bytes<<" new="<<calls<<" delete="<<frees<<std::endl;
  assert(calls==0&&frees==0);
 }
}
