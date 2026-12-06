// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
namespace arsonmix::optic::visual {
inline constexpr int bins=8, ribbons=5, points=97;
inline constexpr float pi=3.14159265358979323846f;
inline float clamp01(float x) noexcept {return std::clamp(x,0.f,1.f);}
struct Features {float level=0,roughness=0;std::array<float,bins> shape{};};
struct Frame {Features input{},output{};std::uint64_t serial=0,epoch=0;};
// Fixed sample-clock 20 ms feature window. Read-only PCM, channel energy
// aggregation rather than an antiphase-canceling mono sum.
class Accumulator {
 int framesPerBin_=120,count_=0,bin_=0;
 float sum_=0,difference_=0,prev_[2]{};
 std::array<float,bins> energy_{};
 std::uint64_t latest_=0;
 static float finiteSample(float x) noexcept {return std::isfinite(x)?std::clamp(x,-8.f,8.f):0.f;}
 static std::uint64_t quant(float x,unsigned max) noexcept {return std::uint64_t(clamp01(x)*float(max)+.5f);}
 void complete() noexcept {
  float total=0,maximum=0;
  for(float e:energy_){total+=e;maximum=std::max(maximum,e);}
  const float rms=std::sqrt(total/float(framesPerBin_*bins));
  latest_=0;
  if(rms>=.0005f&&maximum>0){
   const float level=std::min(1.f,std::sqrt(rms)*1.55f);
   const float rough=std::min(1.f,.5f*std::sqrt(difference_/float(framesPerBin_*bins))/rms);
   latest_=(quant(level,255)<<32)|(quant(rough,255)<<40);
   for(int k=0;k<bins;++k)latest_|=quant(std::sqrt(energy_[std::size_t(k)]/maximum),15)<<(4*k);
  }
  bin_=0;difference_=0;
 }
public:
 void reset(int binFrames) noexcept {
  framesPerBin_=std::clamp(binFrames,1,480);count_=bin_=0;
  sum_=difference_=0;prev_[0]=prev_[1]=0;energy_.fill(0);latest_=0;
 }
 bool consume(const float* l,const float* r,int n) noexcept {
  if(!l||n<=0||n>8192)return false;
  bool done=false;
  for(int i=0;i<n;++i){
   const float a=finiteSample(l[i]),da=a-prev_[0];prev_[0]=a;
   float e=a*a,d=da*da;
   if(r){const float b=finiteSample(r[i]),db=b-prev_[1];prev_[1]=b;e=.5f*(e+b*b);d=.5f*(d+db*db);}
   sum_+=e;difference_+=d;
   if(++count_==framesPerBin_){energy_[std::size_t(bin_++)]=sum_;count_=0;sum_=0;if(bin_==bins){complete();done=true;}}
  }
  return done;
 }
 std::uint64_t packed()const noexcept{return latest_;}
 static Features decode(std::uint64_t v) noexcept {
  Features f;f.level=float((v>>32)&255)/255.f;f.roughness=float((v>>40)&255)/255.f;
  for(int i=0;i<bins;++i)f.shape[std::size_t(i)]=float((v>>(4*i))&15)/15.f;
  return f;
 }
};
// Single producer, GUI reader. All payload words are atomic. Bounded,
// non-waiting coherent read; seq_cst orders paired snapshots. Epoch rejects
// stale hide/reopen/reprepare data; no queue, allocation or PCM history.
class Capture {
 static_assert(std::atomic<std::uint64_t>::is_always_lock_free,"64-bit telemetry requires lock-free atomics");
 std::atomic<std::uint64_t> epoch_{0},seq_{0},packetEpoch_{0},in_{0},out_{0};
 std::uint64_t producerEpoch_=0;
 Accumulator input_,output_;
 int binFrames_=120;
public:
 void prepare(double rate) noexcept {
  binFrames_=std::isfinite(rate)?int(std::lround(std::clamp(rate,400.,192000.)*.0025)):120;invalidate();
 }
 void invalidate() noexcept {epoch_.fetch_add(2,std::memory_order_acq_rel);}
 void enable(bool b) noexcept {const auto e=epoch_.load(std::memory_order_relaxed);if(bool(e&1u)!=b)epoch_.fetch_add(1,std::memory_order_acq_rel);}
 std::uint64_t token()const noexcept{return epoch_.load(std::memory_order_acquire);}
 void begin(std::uint64_t e,const float* l,const float* r,int n) noexcept {
  if(e!=producerEpoch_){input_.reset(binFrames_);output_.reset(binFrames_);producerEpoch_=e;}
  if(e&1u)input_.consume(l,r,n);
 }
 void end(std::uint64_t e,const float* l,const float* r,int n) noexcept {
  if(!(e&1u)||!output_.consume(l,r,n))return;
  seq_.fetch_add(1);in_.store(input_.packed());out_.store(output_.packed());packetEpoch_.store(e);seq_.fetch_add(1);
 }
 bool read(Frame& f)const noexcept {
  const auto e=token(),a=seq_.load();
  if(!(e&1u)||!a||(a&1u))return false;
  const auto p=in_.load(),q=out_.load(),ep=packetEpoch_.load();
  if(seq_.load()!=a||ep!=e||token()!=e)return false;
  f={Accumulator::decode(p),Accumulator::decode(q),a,e};return true;
 }
};
struct Geometry {std::array<std::array<float,points>,ribbons> y{};float energy=0;};
// GUI-only, Figma 53:1132: 490x108, five correlated curves. The original
// SVG pose is the optical reference; actual PCM deforms every path.
class Motion {
 float energy_=0,rough_=0,phase_=0,phaseB_=0,phaseC_=0,balance_=0;
 std::array<float,bins> shape_{};
 static float follow(float old,float target,float dt,float attack,float release) noexcept {
  return old+(target-old)*(1.f-std::exp(-dt/(target>old?attack:release)));
 }
public:
 void reset()noexcept{energy_=rough_=phase_=phaseB_=phaseC_=balance_=0;shape_.fill(0);}
 bool active()const noexcept{return energy_>.004f;}
 void advance(const Frame* f,float dt) noexcept {
  dt=std::clamp(dt,.001f,.1f);
  const float a=f?f->input.level:0,b=f?f->output.level:0,target=std::max(a,b);
  energy_=follow(energy_,target,dt,.045f,.21f);
  if(!target&&energy_<=.004f){reset();return;}
  rough_=follow(rough_,f?.6f*f->input.roughness+.4f*f->output.roughness:0.f,dt,.055f,.15f);
  balance_=follow(balance_,b-a,dt,.08f,.18f);
  for(int i=0;i<bins;++i){
   const float v=f&&target>0?(a*f->input.shape[std::size_t(i)]+b*f->output.shape[std::size_t(i)])/std::max(.001f,a+b):0;
   shape_[std::size_t(i)]=follow(shape_[std::size_t(i)],v,dt,.05f,.18f);
  }
  if(active()){
   const float delta=dt*(1.6f+1.9f*energy_+2.2f*rough_);
   phase_=std::fmod(phase_+delta,2*pi);
   // Each partial wraps independently; fractional multiples of a wrapped
   // phase would otherwise produce a visible jump every few seconds.
   phaseB_=std::fmod(phaseB_+.57f*delta,2*pi);
   phaseC_=std::fmod(phaseC_+.33f*delta,2*pi);
  }
 }
 Geometry geometry()const noexcept {
  // Static spatial envelope is shared; no repeated pow/exp in each ribbon.
  static const auto envelope=[]{
   std::array<float,points> e{};
   for(int k=0;k<points;++k){const float u=float(k)/float(points-1),d=(u-.56f)/.23f;
    e[std::size_t(k)]=std::pow(std::max(0.f,std::sin(pi*u)),1.9f)*(.55f+.45f*std::exp(-d*d));}
   return e;
  }();
  Geometry g;g.energy=energy_;
  for(int i=0;i<ribbons;++i){
   const float j=float(i),offset=j-2.f;
   for(int k=0;k<points;++k){
    const float u=float(k)/float(points-1),t=u*2*pi,bi=u*(bins-1);
    const auto lo=std::size_t(bi),hi=std::min(lo+1,std::size_t(bins-1));
    const float f=bi-float(lo),shape=shape_[lo]+f*(shape_[hi]-shape_[lo]);
    const float twist=.7f*rough_+.6f*balance_;
    const float carrier=(17.f+2.7f*j)*std::sin(2*t+.6f*j+phase_+shape*twist)
     +(6.f+3.f*rough_)*std::sin(3.7f*t-.34f*j-phaseB_+balance_)
     +(3.f+2.f*rough_)*std::sin(5.1f*t+.9f*j+phaseC_+shape*.8f)+offset*shape*2.2f;
    g.y[std::size_t(i)][std::size_t(k)]=std::clamp(54.f+envelope[std::size_t(k)]*carrier*energy_*(.54f+.65f*shape),12.f,96.f);
   }
  }
  return g;
 }
};
} // namespace arsonmix::optic::visual
