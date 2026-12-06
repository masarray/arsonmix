// SPDX-License-Identifier: AGPL-3.0-only
// Offline only. Same diagnostic binary analyzes every historical and current
// PCM pair. No target hint enters the F0 estimator.
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
constexpr double pi=3.14159265358979323846,rate=12000.;
static std::vector<float> read(const char* path){
 std::ifstream f(path,std::ios::binary|std::ios::ate);const auto bytes=f.tellg();
 if(bytes<=0||bytes%16||bytes>std::streamoff(48000*60*4))throw std::runtime_error("invalid PCM");
 std::vector<float> x(size_t(bytes)/4);f.seekg(0);f.read(reinterpret_cast<char*>(x.data()),bytes);
 if(!f)throw std::runtime_error("PCM read");
 // 4:1 boxcar decimation. Fundamental estimation, not high-band measurement.
 std::vector<float> y(x.size()/4);for(size_t i=0;i<y.size();++i){double a=0;for(int j=0;j<4;++j){const float v=x[4*i+j];if(!std::isfinite(v))throw std::runtime_error("invalid PCM");a+=v;}y[i]=float(a*.25);}
 return y;
}
static double f0(const std::vector<float>& x,size_t center){
 constexpr int minLag=5,maxLag=480,half=240;
 if(center<half+maxLag+2||center+half>=x.size())return 0;
 const size_t a=center-half,b=center+half;
 double xx=0,mx=0;for(size_t i=a;i<b;++i){xx+=double(x[i])*x[i];mx+=x[i];}
 constexpr double inv=1./(2*half);
 const double aa=xx-mx*mx*inv;
 if(aa*inv<.000064)return 0;
 std::array<double,maxLag+2> q{},height{},offset{};
 // Rolling energy/mean avoids recomputing them for each lag.
 double yy=0,my=0;for(size_t i=a-minLag;i<b-minLag;++i){yy+=double(x[i])*x[i];my+=x[i];}
 for(int lag=minLag;lag<=maxLag+1;++lag){
  double ab=0;
  for(size_t i=a;i<b;++i)ab+=double(x[i])*x[i-size_t(lag)];
  q[lag]=(ab-mx*my*inv)/std::sqrt(std::max(aa*(yy-my*my*inv),1e-20));
  const double add=x[a-size_t(lag)-1],remove=x[b-size_t(lag)-1];
  yy+=add*add-remove*remove;my+=add-remove;
 }
 double best=0;
 for(int lag=minLag+1;lag<=maxLag;++lag){
  const double l=q[lag-1],m=q[lag],r=q[lag+1],d=l-2*m+r;
  if(m<l||m<=r||d>=-1e-10)continue;
  offset[lag]=std::clamp(.5*(l-r)/d,-.5,.5);
  height[lag]=m-.25*(l-r)*offset[lag];
  best=std::max(best,height[lag]);
 }
 if(best<.76)return 0;
 for(int lag=minLag+1;lag<=maxLag;++lag)if(height[lag]>=.76&&height[lag]>=best*.9)return rate/(lag+offset[lag]);
 return 0;
}
static void selfTest(){
 // Include the two old estimator blind spots: 32.5 Hz and >1 kHz.
 for(double hz:{32.5,38.,65.,87.,265.,535.,1065.,1800.}){
  std::vector<float> x(12000);for(size_t i=0;i<x.size();++i){const double p=2*pi*hz*i/rate;x[i]=float(.2*std::sin(p)+.15*std::sin(2*p)+.07*std::sin(3*p));}
  const double y=f0(x,6000),err=1200*std::log2(y/hz);
  std::cout<<"wide_oracle "<<hz<<" "<<y<<" "<<err<<"\n";
  if(y<=0||std::abs(err)>35)throw std::runtime_error("wide F0 oracle");
 }
}
int main(int argc,char** argv){
 try{
  if(argc==2&&std::string(argv[1])=="--self-test"){selfTest();return 0;}
  const bool trajectory=argc==5&&std::string(argv[4])=="--trajectory";
  if(argc!=4&&!trajectory)throw std::runtime_error("input.f32 output.f32 semitones [--trajectory]");
  const auto x=read(argv[1]),y=read(argv[2]);if(x.size()!=y.size())throw std::runtime_error("length mismatch");
  const double shift=std::stod(argv[3]);if(!std::isfinite(shift)||std::abs(shift)>12)throw std::runtime_error("shift");
  if(trajectory){
   std::cout<<"time_s,source_hz,wet_hz\n";
   for(size_t i=720;i+240<x.size();i+=120)
    std::cout<<double(i)/rate<<","<<f0(x,i)<<","<<f0(y,i)<<"\n";
   return 0;
  }
  unsigned n=0,t=0,d=0,u=0,run=0,maxRun=0;std::vector<double> errors;
  for(size_t i=720;i+240<x.size();i+=240){
   const double a=f0(x,i);if(a<65||a>900){run=0;continue;}
   ++n;const double b=f0(y,i);
   if(b<=0){++u;run=0;continue;}
   const double cents=1200*std::log2(b/a),err=std::abs(cents-100*shift);
   errors.push_back(err);if(err<=100)++t;
   if(std::abs(cents)<=100){++d;maxRun=std::max(maxRun,++run);}else run=0;
  }
  std::sort(errors.begin(),errors.end());
  std::cout<<"wide_pcm,"<<n<<","<<t<<","<<d<<","<<u<<","<<maxRun<<","<<(errors.empty()?-1.:errors[errors.size()/2])<<"\n";
  return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
