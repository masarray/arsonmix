// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// Offline renderer only. No production include, storage, I/O or callback work.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <vector>
namespace optic_offline {
class Trace {
 struct Hop {
  std::size_t count=0,grainSamples=0,burstSamples=0;
  double waveEnergy=0.,ratio=0.,rho=0.,period=0.,cursorError=0.,signedError=0.,grainWeight=0.;
  std::uint64_t holds=0,slips=0,canonicalHash=14695981039346656037ull;
  double burstWeight=0.;
 };
 std::size_t n_,delay_,hop_;
 std::vector<double> coverage_;
 std::vector<Hop> hops_;
 // Fractional center occupancy proxy, NOT the full FIR support or proof
 // that a phoneme was lost. Complementary gain is tracked before FIR/norm.
 void visit(double at,double weight) noexcept {
  if(weight<=0.||at<=-1.||at>=double(n_))return;
  const auto i=std::int64_t(std::floor(at));const double f=at-double(i);
  if(i>=0)coverage_[std::size_t(i)]+=weight*(1.-f);
  if(i+1<std::int64_t(n_))coverage_[std::size_t(i+1)]+=weight*f;
 }
 // Hash exact bit patterns of the canonical cursor path, excluding the
 // output overlay and its disposable source. Offline only, every sample.
 template<class T> static void hash(std::uint64_t& h,T value)noexcept{
  unsigned char bytes[sizeof(T)];std::memcpy(bytes,&value,sizeof(T));
  for(auto b:bytes){h^=b;h*=1099511628211ull;}
 }
public:
 Trace(std::size_t n,std::size_t delay,std::size_t hop):n_(n),delay_(delay),hop_(hop),
  coverage_(n),hops_((n+hop-1)/hop){}
 void record(std::int64_t clock,double old,double next,float v,float w,double ratio,float rho,double period,
  std::uint64_t holds,std::uint64_t slips,double grain,float gw,double burst,float bw,float l,float r) noexcept {
  if(clock<std::int64_t(delay_)||clock-std::int64_t(delay_)>=std::int64_t(n_))return;
  const auto i=std::size_t(clock)-delay_;auto& h=hops_[i/hop_];
  // Additive spectral residual is not a complementary full-band mix.
  // Keep occupancy and cursor error canonical only; report the residual
  // weight separately, not as a claim about exact spectral coverage.
  const double a=(1.-gw)*v,b=(1.-gw)*w,g=gw,bb=(1.-gw)*bw;
  (void)burst;visit(old,a);visit(next,b);visit(grain,g);
  hash(h.canonicalHash,old);hash(h.canonicalHash,next);hash(h.canonicalHash,ratio);hash(h.canonicalHash,rho);hash(h.canonicalHash,period);hash(h.canonicalHash,holds);hash(h.canonicalHash,slips);hash(h.canonicalHash,grain);hash(h.canonicalHash,gw);
  h.burstSamples+=bb>0.;h.burstWeight+=bb;
  ++h.count;h.grainSamples+=gw>0.f;h.grainWeight+=g;
  h.waveEnergy+=.5*(double(l)*l+double(r)*r);
  h.ratio+=ratio;h.rho+=rho;h.period+=period;h.holds=holds;h.slips=slips;
  h.cursorError+=a*std::abs(old-double(i))+b*std::abs(next-double(i))+g*std::abs(grain-double(i));
  h.signedError+=a*(old-double(i))+b*(next-double(i))+g*(grain-double(i));
 }
 void write(const char* path,const std::vector<float>& dry,const std::vector<float>& wet) const {
  std::ofstream out(path);out<<std::setprecision(12);
  out<<"source_sample,count,source_energy,wave_energy,final_energy,unvisited_samples,unvisited_source_energy,mean_center_occupancy,mean_abs_cursor_error_samples,mean_signed_cursor_error_samples,mean_ratio,mean_rho,mean_period_samples,phase_holds_total,phase_slips_total,grain_samples,mean_grain_weight,burst_samples,mean_burst_weight,canonical_hash\n";
  for(std::size_t k=0;k<hops_.size();++k){
   const auto start=k*hop_,end=std::min(n_,start+hop_);const auto& h=hops_[k];
   if(h.count!=end-start)throw std::runtime_error("trace coverage");
   double dryE=0.,wetE=0.,missE=0.,occupancy=0.;std::size_t missed=0;
   for(auto i=start;i<end;++i){
    const double e=double(dry[i])*dry[i];dryE+=e;wetE+=double(wet[i])*wet[i];
    occupancy+=coverage_[i];
    if(coverage_[i]<=1.e-6){++missed;missE+=e;}
   }
   const double n=double(h.count);
   out<<start<<','<<h.count<<','<<dryE/n<<','<<h.waveEnergy/n<<','<<wetE/n<<','<<missed<<','<<missE/n<<','<<occupancy/n<<','<<h.cursorError/n<<','<<h.signedError/n<<','<<h.ratio/n<<','<<h.rho/n<<','<<h.period/n<<','<<h.holds<<','<<h.slips<<','<<h.grainSamples<<','<<h.grainWeight/n<<','<<h.burstSamples<<','<<h.burstWeight/n<<','<<h.canonicalHash<<'\n';
  }
  if(!out)throw std::runtime_error("trace write");
 }
};
inline Trace* active=nullptr;
inline void capture(std::int64_t clock,double old,double next,float v,float w,double ratio,float rho,double period,
 std::uint64_t holds,std::uint64_t slips,double grain,float gw,double burst,float bw,float l,float r) noexcept {
 if(active)active->record(clock,old,next,v,w,ratio,rho,period,holds,slips,grain,gw,burst,bw,l,r);
}
} // namespace optic_offline
