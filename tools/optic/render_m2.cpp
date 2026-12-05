// SPDX-License-Identifier: AGPL-3.0-only
#ifdef OPTIC_OFFLINE_TRACE
#include "OpticOfflineTrace.h"
#define ARSONMIX_OPTIC_TRACE_SAMPLE(...) ::optic_offline::capture(__VA_ARGS__)
#define ARSONMIX_OPTIC_TRACE_DECISION(...) ::optic_offline::captureDecision(__VA_ARGS__)
#endif
#include "../../engine/builtin_fx/optic/OpticCore.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>
#include <string>
using namespace arsonmix::optic;
// Offline only. Raw little-endian IEEE float PCM from controlled corpus tool.
// Absolute callback clock, flush aligned dry delay for length-matched evidence.
// Independent offline pitch diagnostic. Boxcar-decimate 48k PCM to 6k,
// compare normalized correlations over 40 ms, and select the earliest
// credible periodic peak rather than searching for the requested target.
// This is a diagnostic for monophonic voice only, not a perceptual score.
static std::vector<float> decimate(const std::vector<float>& x,size_t n){
 std::vector<float> y(n/8);
 for(size_t i=0;i<y.size();++i){float sum=0;for(size_t j=0;j<8;++j)sum+=x[i*8+j];y[i]=sum*.125f;}
 return y;
}
static double offlineF0(const std::vector<float>& x,size_t center){
 constexpr int minLag=3,maxLag=150,half=120;
 if(center<half+maxLag||center+half>=x.size())return 0;
 const size_t a=center-half,b=center+half;
 double energy=0,mean=0;
 for(size_t i=a;i<b;++i){mean+=x[i];energy+=x[i]*x[i];}
 mean/=double(b-a);
 if(energy/(b-a)-mean*mean<.000064)return 0;
 std::array<double,maxLag+2> q{};double best=0;
 for(int lag=minLag;lag<=maxLag+1;++lag){
  double ab=0,aa=0,bb=0,ma=0,mb=0;
  for(size_t i=a;i<b;++i){const double u=x[i],v=x[i-size_t(lag)];ab+=u*v;aa+=u*u;bb+=v*v;ma+=u;mb+=v;}
  const double inv=1./(b-a);ab-=ma*mb*inv;aa-=ma*ma*inv;bb-=mb*mb*inv;
  q[lag]=ab/std::sqrt(std::max(aa*bb,1e-20));
  if(lag<=maxLag)best=std::max(best,q[lag]);
 }
 if(best<.76)return 0;
 for(int lag=minLag+1;lag<=maxLag;++lag){
  const double left=q[lag-1],mid=q[lag],right=q[lag+1];
  if(mid<.76||mid<best*.90||mid<left||mid<=right)continue;
  const double d=left-2*mid+right;
  return 6000./(lag+std::clamp(.5*(left-right)/d,-.5,.5));
 }
 return 0;
}
struct PitchEvidence{unsigned voiced=0,target=0,original=0,unresolved=0,maxDryRun=0,maxBadRun=0,dropouts=0;double medianAbsCents=-1;};
static PitchEvidence pitchEvidence(const std::vector<float>& dry,const std::vector<float>& wet,size_t n,float shift){
 PitchEvidence result;
 const auto x=decimate(dry,n),y=decimate(wet,n);
 std::vector<double> errors;errors.reserve(x.size()/120);
 unsigned dryRun=0,badRun=0;
 for(size_t i=300;i+120<x.size();i+=120){
  const double a=offlineF0(x,i);if(a<65||a>900){dryRun=badRun=0;continue;}
  ++result.voiced;
  const double b=offlineF0(y,i);
  double xe=0,ye=0;for(size_t j=i-60;j<i+60;++j){xe+=x[j]*x[j];ye+=y[j]*y[j];}
  if(ye<xe*.0625)++result.dropouts;
  if(b<=0){++result.unresolved;dryRun=0;result.maxBadRun=std::max(result.maxBadRun,++badRun);continue;}
  const double cents=1200*std::log2(b/a),err=std::abs(cents-100*shift);
  errors.push_back(err);
  if(err<=100){++result.target;badRun=0;}else result.maxBadRun=std::max(result.maxBadRun,++badRun);
  if(std::abs(cents)<=100){++result.original;result.maxDryRun=std::max(result.maxDryRun,++dryRun);}else dryRun=0;
 }
 if(!errors.empty()){std::sort(errors.begin(),errors.end());result.medianAbsCents=errors[errors.size()/2];}
 return result;
}
int main(int argc,char** argv){
 try{
  #ifdef OPTIC_OFFLINE_TRACE
  if(argc!=7)throw std::runtime_error("input.f32 rate preset-index profile output.f32 trace.csv");
  #else
  if(argc!=6)throw std::runtime_error("input.f32 rate preset-index profile output.f32");
  #endif
  const double rate=std::stod(argv[2]);const auto index=std::stoul(argv[3]);const int mode=std::stoi(argv[4]);
  if(index>=presets.size()||mode!=5)throw std::runtime_error("current renderer supports waveform profile 5 only");
  auto core=std::make_unique<Core>();if(!core->prepare(rate)||!core->setSettings(presets[index].sound))throw std::runtime_error("prepare");
  std::ifstream src(argv[1],std::ios::binary|std::ios::ate);const auto bytes=src.tellg();
  if(bytes<=0||bytes%4||bytes>std::streamoff(192000*60*4))throw std::runtime_error("invalid PCM length");
  const size_t n=size_t(bytes)/sizeof(float);const size_t delay=size_t(core->latencySamples());
  std::vector<float> dry(n),l(n+delay),r(n+delay);src.seekg(0);src.read(reinterpret_cast<char*>(dry.data()),bytes);
  if(!src)throw std::runtime_error("PCM read");
  for(float v:dry)if(!std::isfinite(v)||std::abs(v)>1.f)throw std::runtime_error("PCM value");
  std::copy(dry.begin(),dry.end(),l.begin());r=l;
  #ifdef OPTIC_OFFLINE_TRACE
  optic_offline::Trace trace(n,delay,size_t(std::lround(rate*.008)));
  optic_offline::active=&trace;
  #endif
  double total=0;std::vector<double> costs;costs.reserve(l.size()/128+1);
  for(size_t at=0;at<l.size();){
   int block=int(std::min<size_t>(128,l.size()-at));auto t=std::chrono::steady_clock::now();
   core->process(l.data()+at,r.data()+at,block);
   if(core->faulted())throw std::runtime_error("continuous renderer fault");
   const double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-t).count();
   total+=elapsed;costs.push_back(elapsed/(block/rate));
at+=size_t(block);
  }
  double x2=0,y2=0,d2=0,xy=0,peak=0;
  for(size_t i=0;i<n;++i){
   const double x=dry[i],y=.5*(l[i+delay]+r[i+delay]);
   if(!std::isfinite(y)||!std::isfinite(l[i+delay])||!std::isfinite(r[i+delay]))throw std::runtime_error("nonfinite PCM");
   x2+=x*x;y2+=y*y;d2+=(x-y)*(x-y);xy+=x*y;peak=std::max({peak,std::abs(double(l[i+delay])),std::abs(double(r[i+delay]))});
   l[i]=float(y);
  }
  #ifdef OPTIC_OFFLINE_TRACE
  optic_offline::active=nullptr;
  trace.write(argv[6],dry,l);
  #endif
  if(x2<1.e-8||y2<1.e-8||peak>4.)throw std::runtime_error("silent or unbounded output");
  std::ofstream dst(argv[5],std::ios::binary);dst.write(reinterpret_cast<const char*>(l.data()),std::streamsize(n*sizeof(float)));
  if(!dst)throw std::runtime_error("PCM write");
  std::sort(costs.begin(),costs.end());
  std::cout<<"recorded,"<<presets[index].id<<","<<mode<<","<<rate<<","<<delay<<","<<std::sqrt(x2/n)<<","<<std::sqrt(y2/n)<<","<<peak<<","<<std::sqrt(d2/x2)<<","<<xy/std::sqrt(x2*y2)<<","<<0<<","<<0<<","<<total/(l.size()/rate)<<","<<costs[size_t(.99*(costs.size()-1))]<<","<<costs.back()<<"\n";
  if(rate==48000.&&(index==0||index==1||index==12)){
   const auto p=pitchEvidence(dry,l,n,characters[unsigned(presets[index].sound.character)].pitch);
   std::cout<<"pitch_pcm,"<<presets[index].id<<","<<mode<<","<<p.voiced<<","<<p.target<<","<<p.original<<","<<p.unresolved<<","<<p.medianAbsCents<<"\n";
   std::cout<<"continuity,"<<presets[index].id<<","<<mode<<","<<p.voiced<<","<<p.maxDryRun<<","<<p.maxBadRun<<","<<p.dropouts<<"\n";
  }
  return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
