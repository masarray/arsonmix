// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/optic/OpticNativeCore.h"
#include "../engine/builtin_fx/optic/OpticLiquidLight.h"
#include <limits>
#include <cassert>
#include <iostream>
#include <vector>
using namespace arsonmix::optic;
static void testLiquidLight(){
 namespace v=arsonmix::optic::visual;
 v::Capture c;c.prepare(48000);c.enable(true);
 std::array<float,960> a{},b{},anti{},zero{};
 for(std::size_t i=0;i<a.size();++i){a[i]=i<480?.25f:0.f;b[i]=i>=480?.25f:0.f;anti[i]=-a[i];}
 auto capture=[&](const auto& l,const auto& r,int block){
  const auto token=c.token();for(int at=0;at<960;at+=block){const auto n=std::min(block,960-at);c.begin(token,l.data()+at,r.data()+at,n);c.end(token,l.data()+at,r.data()+at,n);}
  v::Frame f;assert(c.read(f));return f;
 };
 const auto first=capture(a,anti,127),second=capture(b,b,251);
 assert(first.input.level==second.input.level&&first.input.level>.2f);
 assert(first.input.shape[0]>first.input.shape[7]&&second.input.shape[7]>second.input.shape[0]);
 v::Motion x,y;for(int i=0;i<12;++i){x.advance(&first,1.f/60);y.advance(&second,1.f/60);}
 const auto gx=x.geometry(),gy=y.geometry();assert(gx.y!=gy.y&&x.active());
 for(const auto& line:gx.y)for(float q:line)assert(std::isfinite(q)&&q>=12&&q<=96);
 const auto before=x.geometry();x.advance(&first,1.f/60);assert(before.y!=x.geometry().y);
 // Many phase wraps at a constant sustained voice: reject visible jumps.
 for(int i=0;i<60;++i)x.advance(&first,1.f/60);
 for(int i=0;i<1200;++i){
  const auto old=x.geometry();x.advance(&first,1.f/60);const auto next=x.geometry();
  for(int j=0;j<v::ribbons;++j)for(int k=0;k<v::points;++k)
   assert(std::abs(old.y[std::size_t(j)][std::size_t(k)]-next.y[std::size_t(j)][std::size_t(k)])<8.f);
 }
 const auto silence=capture(zero,zero,128);assert(silence.input.level==0&&silence.output.level==0);
 for(int i=0;i<180;++i)x.advance(&silence,1.f/60);
 assert(!x.active());
 c.enable(false);v::Frame hidden;assert(!c.read(hidden));c.enable(true);assert(!c.read(hidden));
 const auto reopened=capture(a,anti,193);assert(reopened.epoch!=first.epoch&&reopened.serial>first.serial);
 a[0]=std::numeric_limits<float>::infinity();a[1]=std::numeric_limits<float>::quiet_NaN();
 const auto finite=capture(a,anti,960);assert(std::isfinite(finite.input.level)&&std::isfinite(finite.input.roughness));
 c.invalidate();assert(!c.read(hidden));
 std::cout<<"LIQUID_LIGHT sample clock, equal-RMS geometry, stereo energy, finite, motion, silence and epoch PASS\n";
}
int main(){
 testLiquidLight();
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
  // Regression: active PCM alone must consume every latest preset. The
  // old test manually consumed edits and masked the actual FIELD failure.
  for(std::size_t i:{0u,10u,12u,1u,3u,11u}){
   assert(native->port.recall(i));assert(!native->quiescent());
   assert(core->setSettings(fieldPreset(i)));
   for(int block=0;block<24;++block){
    for(int j=0;j<251;++j){l[j]=x[j]=float(.19*std::sin((block*251+j)*.033)+.035*std::sin((block*251+j)*.51));r[j]=y[j]=-.7f*l[j];}
    assert(native->render(l.data(),r.data(),251));assert(native->quiescent());
    core->process(x.data(),y.data(),251);
    assert(std::equal(l.begin(),l.begin()+251,x.begin())&&std::equal(r.begin(),r.begin()+251,y.begin()));
   }
  }
  assert(native->port.recall(0));assert(!native->quiescent());
  assert(native->render(l.data(),nullptr,127));assert(native->quiescent());
  // Coalesce rapid changes; a silent valid render still applies latest intent.
  assert(native->port.recall(12));assert(native->port.recall(10));assert(native->port.recall(0));
  auto s=native->port.requested();s.mix=0;s.outputDb=-6;assert(native->port.submit(s));assert(!native->quiescent());
  std::fill_n(l.begin(),127,0.f);std::fill_n(r.begin(),127,0.f);
  assert(native->render(l.data(),r.data(),127));assert(native->quiescent());
  for(int k=0;k<16;++k)assert(native->render(l.data(),r.data(),127));
  for(float f:l)assert(std::isfinite(f));
  native->release();assert(!native->ready());assert(!native->render(l.data(),r.data(),127));
  std::cout<<"native port, state, exact stereo PCM, mono, recall, latency "<<rate<<" PASS\n";
 }
}
