// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <utility>
#if defined(OPTIC_OFFLINE_DISABLE_SPECTRAL) && !defined(ARSONMIX_OPTIC_TRACE_SAMPLE)
#error "Spectral counterfactual is offline trace only"
#endif
namespace arsonmix::optic {
// Only called by prepare with bounded sample-rate-derived sizes.
inline std::size_t historyCapacity(std::size_t needed) noexcept {
 std::size_t size=1;while(size<needed)size*=2;return size;
}
// Fixed-delay, waveform-aligned varispeed overlap. No F0 gate or raw fallback.
// One render owner. History allocated to sample-rate capacity at prepare; fixed during render.
class WaveVoice final {
 using Index=std::int64_t;
 static constexpr int MaxSize=16384,R=12,T=2*R,P=64,C=9;
 static constexpr double Pi=3.14159265358979323846;
 std::array<std::unique_ptr<float[]>,2> ring_{};
 std::unique_ptr<float[]> mono_,side_;
 std::size_t historySize_=0,historyMask_=0;
 std::array<float,128> reference_{};
 std::array<float,512> envelope_{}; // 2 kHz causal source-energy history
 float envelopeState_=0.f,envelopeAlpha_=1.f;
 // Causal high-band source contour, sampled on the existing envelope clock.
 // Only the nonperiodic fallback may use it; accepted cycle holds/slips
 // return before this steering, and isolated transient grains take priority.
 std::array<float,512> brightEnvelope_{};
 std::array<float,2> brightLo1_{},brightLo2_{};
 float brightPole_=0,brightState_=0;
 int brightSamples_=0;
 std::uint64_t consonantAnchors_=0;
 int envelopeStride_=1,envelopeClock_=0;
 // Isolated short-event scheduler. Only engaged for deep downward shifts.
 float eventEnergy_=0.f,eventA_=1.f,eventPeak_=0.f;
 int quiet_=0,eventLength_=0,eventTail_=0,quietMin_=0,eventMax_=0,tailMin_=0;
 Index eventStart_=0,eventLast_=0,grainStart_=0,grainEnd_=0,grainCenter_=0;
 bool eventActive_=false,grainValid_=false;
 double grainRatio_=1.;
 #ifndef OPTIC_OFFLINE_DISABLE_SPECTRAL
 // Source spectral power history: 128 entries at 2 kHz covers 64 ms.
 // Reuse the existing 1.8 kHz high-band state/history; only the 0.9–1.8
 // kHz complementary residual requires new analysis storage.
 std::array<float,128> midEnvelope_{};
 std::array<float,2> midLo1_{},midLo2_{},resLo1_{},resLo2_{},resHi1_{},resHi2_{};
 float midPole_=0.f,midState_=0.f,resLoA_=0.f,resHiA_=0.f;
 float midGain_=0.f,highGain_=0.f;
 std::array<float,2> wetLo1_{},wetLo2_{},wetHi1_{},wetHi2_{};
 float wetMid_=0.f,wetHigh_=0.f,wetLoA_=0.f,wetHiA_=0.f;
 float midApply_=0.f,highApply_=0.f,midTarget_=0.f,highTarget_=0.f;
 // Decimated canonical output, not a secondary phase owner. 512 samples
 // cover the 40 ms support plus the longest admitted 30 Hz output cycle.
 std::array<std::array<float,512>,2> carrierHistory_{};
 int carrierStride_=1,carrierFill_=0;
 float carrierBudget_=0.f;bool carrierBound_=false;
 double residualSource_=0.;
 Index protectedUntil_=0;
 int coherentHistory_=0;
 #endif
 // Phonetic lane is a source-clock prediction residual, independent of
 // the canonical waveform splice. Reuse the existing causal PCM history.
 struct PhonFilter {float b0=0,b1=0,b2=0,a1=0,a2=0;};
 struct PhonState {float z1=0,z2=0;};
 std::array<PhonFilter,2> phonFilters_{};
 std::array<std::array<PhonState,2>,2> phonStates_{};
 float phonTarget_=0.f,phonBlend_=0.f,phonAlpha_=0.f,phonEnergy_=0.f;
 std::array<double,2> phonPeriod_{},phonPrevious_{};
 std::array<float,2> phonNoise_{},phonPreviousNoise_{};
 double ratio_=1,target_=1,alpha_=0,old_=0,next_=0;
 double sourceRate_=48000,period_=0;
 std::uint64_t phaseHolds_=0,phaseSlips_=0;
 float rho_=1;
 Index clock_=0;
 int hop_=0,delay_=0,search_=0,coarse_=0,span_=0,stride_=0,phase_=0;
 bool ready_=false,started_=false,fault_=false;
 float raw(int lane,Index i)const noexcept{return i<0?0.f:ring_[lane][std::size_t(i)&historyMask_];}
 float mono(double x,bool side=false)const noexcept{
  const Index i=Index(std::floor(x));const float f=float(x-i);
  const auto& lane=side?side_:mono_;
  const auto at=[&](Index n){return n<0?0.f:lane[std::size_t(n)&historyMask_];};
  return at(i)+(at(i+1)-at(i))*f;
 }
 float energyAt(double source)const noexcept{
  if(source<0.)return 0.f;
  const double at=std::min(source/envelopeStride_,double(clock_/envelopeStride_));const auto i=Index(at);const float f=float(at-i);
  const float a=envelope_[std::size_t(i)&511];
  const float b=i>=clock_/envelopeStride_?a:envelope_[std::size_t(i+1)&511];
  return a+(b-a)*f;
 }
 float brightAt(double source)const noexcept{
  if(source<0.)return 0.f;
  const double at=std::min(source/envelopeStride_,double(clock_/envelopeStride_));
  const auto i=Index(at);const float f=float(at-i);
  const float a=brightEnvelope_[std::size_t(i)&511];
  const float b=i>=clock_/envelopeStride_?a:brightEnvelope_[std::size_t(i+1)&511];
  return a+(b-a)*f;
 }
 // Causal detector at 2 kHz; a very quiet lead-in and tail are required.
 // A sustained vowel cannot qualify. Schedule before the delayed output
 // reaches the event, without delaying the audio path or changing ratio.
 void observeEvent(float l,float r)noexcept{
  const float e=.5f*(l*l+r*r);
  eventEnergy_+=eventA_*(e-eventEnergy_);
  if(envelopeClock_!=0)return;
  constexpr float floor=2.e-6f,start=1.e-5f;
  if(!eventActive_){
   if(eventEnergy_<floor){quiet_=std::min(quiet_+1,quietMin_);return;}
   if(eventEnergy_>start&&quiet_>=quietMin_){
    eventActive_=true;eventStart_=eventLast_=clock_;eventPeak_=eventEnergy_;
    eventLength_=1;eventTail_=0;
   }
   quiet_=0;return;
  }
  ++eventLength_;eventPeak_=std::max(eventPeak_,eventEnergy_);
  if(eventEnergy_>std::max(floor,eventPeak_*.015f)){eventLast_=clock_;eventTail_=0;}
  else ++eventTail_;
  if(eventLength_>eventMax_+tailMin_){eventActive_=false;quiet_=0;return;}
  if(eventTail_<tailMin_)return;
  if(eventPeak_>2.e-5f&&eventLast_-eventStart_<=Index(eventMax_)*envelopeStride_&&
     ratio_<=.65&&target_<=.65&&std::abs(ratio_-target_)<.005){
   const Index center=(eventStart_+eventLast_)/2;
   // The support covers even an early/late normal read head. At 32 ms
   // nominal delay this scheduling is causal; reject late detections.
   const Index begin=eventStart_+delay_-search_-hop_/2;
   const Index end=eventLast_+delay_+search_+hop_;
   if(begin>=clock_&&(!grainValid_||begin>grainEnd_)){
    grainStart_=begin;grainEnd_=end;grainCenter_=center+delay_;
    grainRatio_=ratio_;grainValid_=true;
   }
  }
  eventActive_=false;quiet_=std::min(eventTail_,quietMin_);
 }
 const float* kernel(int c,int p)const noexcept{return table_.data()+(c*(P+1)+p)*T;}
 std::array<float,C*(P+1)*T> table_{};
 void read(double x,float& l,float& r)noexcept{
  const Index i=Index(std::floor(x));
  if(i+R>clock_||clock_-(i-R+1)>=Index(historySize_)){fault_=true;l=r=0;return;}
  const double ph=(x-i)*P;const int p=std::clamp(int(ph),0,P-1);const float pf=float(ph-p);
  const double cf=(1.-1./std::max(1.,ratio_))*2*(C-1);const int c=std::clamp(int(cf),0,C-2);const float cw=float(std::clamp(cf-c,0.,1.));
  const float *a=kernel(c,p),*b=kernel(c,p+1),*d=kernel(c+1,p),*e=kernel(c+1,p+1);
  l=r=0;
  const Index first=i-R+1;
  if(first>=0){
   auto at=std::size_t(first)&historyMask_;
   if(cw==0.f){
    for(int j=0;j<T;++j){const float k=a[j]+(b[j]-a[j])*pf;
     l+=k*ring_[0][at];r+=k*ring_[1][at];at=(at+1)&historyMask_;}
   }else{
    for(int j=0;j<T;++j){const float v=a[j]+(b[j]-a[j])*pf,w=d[j]+(e[j]-d[j])*pf;
     const float k=v+(w-v)*cw;l+=k*ring_[0][at];r+=k*ring_[1][at];at=(at+1)&historyMask_;}
   }
  }else{
   for(int j=0;j<T;++j){const float v=a[j]+(b[j]-a[j])*pf,w=d[j]+(e[j]-d[j])*pf;
    const float k=v+(w-v)*cw;const Index at=first+j;l+=k*raw(0,at);r+=k*raw(1,at);}
  }
 }
 // YIN-style cumulative mean-normalized squared difference on the
 // source clock around the outgoing cursor. No output F0 or target hint.
 // First credible local minimum prevents selecting arbitrary subharmonics.
 // Analysis bounds are checked before any circular history access.
 double sourcePeriod(double center,bool side,float* innovation=nullptr)const noexcept{
  if(innovation)*innovation=-1.f;
  constexpr int cap=160;
  const double fs=sourceRate_/stride_;
  const int n=std::min(cap,int(std::lround(fs*.014)));
  const int first=std::max(2,int(fs/450.)),last=std::min(cap-2,int(fs/60.));
  const double start=center-.5*n*stride_;
  if(start<0||start<double(clock_)-double(historySize_)+2||
     start+(n+last+1)*stride_+1>double(clock_))return 0.;
  // Every lag uses the same uniformly spaced source history. Interpolate
  // once, not n*last times; preserve arithmetic and selected period.
  std::array<float,2*cap> samples{};
  std::array<float,cap> q{};
  for(int j=0;j<n+last+1;++j)samples[j]=mono(start+j*stride_,side);
  double energy=0.;
  for(int j=0;j<n;++j){const float z=samples[j];energy+=z*z;}
  if(energy<n*1.e-8){if(innovation)*innovation=0.f;return 0.;}
  if(innovation)*innovation=1.f;
  q[0]=1;double cumulative=0;
  for(int lag=1;lag<=last+1;++lag){
   double d=0;for(int j=0;j<n;++j){const double diff=samples[j]-samples[j+lag];d+=diff*diff;}
   cumulative+=d;q[lag]=float(d*lag/std::max(cumulative,1.e-20));
  }
  for(int lag=first;lag<=last;++lag){
   const double a=q[lag-1],b=q[lag],c=q[lag+1],curvature=a-2*b+c;
   if(b<.30&&b<=a&&b<c){
    const double fraction=curvature>1.e-10?std::clamp(.5*(a-c)/curvature,-.5,.5):0.;
    if(innovation)*innovation=float(std::sqrt(std::clamp(b/.30,0.,1.)));
    return (lag+fraction)*stride_;
   }
  }
  return 0.;
 }
 // Estimate each stereo analysis lane separately. A common mono F0
 // must not erase an independent side signal. Existing YIN estimator
 // is evaluated on the source timeline, not the displaced read head.
 void schedulePhonetic()noexcept{
  phonPrevious_=phonPeriod_;phonPreviousNoise_=phonNoise_;
  const double center=double(clock_-delay_)+.5*(hop_-1);
  for(int c=0;c<2;++c){
   phonPeriod_[c]=sourcePeriod(center,c!=0,&phonNoise_[c]);
   // At startup an incomplete analysis may not veto a real onset.
   if(phonNoise_[c]<0.f)phonNoise_[c]=1.f;
  }
 }
 float phonResidual(int c,double at,double period)const noexcept{
  const auto sample=[&](double x){const Index i=Index(std::floor(x));return i>=0&&i+1<=clock_&&clock_-i<Index(historySize_)?mono(x,c!=0):0.f;};
  const float x=sample(at);
  if(period<=0.||at-period<0.||at+period+1>clock_||clock_-(at-period)>=historySize_-1)return x;
  // Symmetric cycle prediction preserves source timing. Normalize the
  // innovation for uncorrelated noise; periodic energy cancels.
  return .81649658f*(x-.5f*(sample(at-period)+sample(at+period)));
 }
 void renderPhonetic(float w,float& l,float& r,float& mask)noexcept{
  l=r=mask=0.f;
  phonBlend_+=phonAlpha_*(phonTarget_-phonBlend_);
  if(std::abs(phonTarget_-phonBlend_)<1.e-6f)phonBlend_=phonTarget_;
  if(phonBlend_==0.f){phonStates_={};phonPeriod_={};phonPrevious_={};phonNoise_={};phonPreviousNoise_={};phonEnergy_=0.f;return;}
  if(clock_<delay_)return;
  const double at=double(clock_-delay_);
  float lane[2]{};
  for(int c=0;c<2;++c){
   float x=phonPreviousNoise_[c]*phonResidual(c,at,phonPrevious_[c]);
   if(phonPeriod_[c]!=phonPrevious_[c]||phonNoise_[c]!=phonPreviousNoise_[c])x+=w*(phonNoise_[c]*phonResidual(c,at,phonPeriod_[c])-x);
   for(int j=0;j<2;++j){auto& z=phonStates_[c][j];const auto& f=phonFilters_[j];
    const float y=f.b0*x+z.z1;z.z1=f.b1*x-f.a1*y+z.z2;z.z2=f.b2*x-f.a2*y;
    if(std::abs(z.z1)<1.e-20f)z.z1=0.f;
    if(std::abs(z.z2)<1.e-20f)z.z2=0.f;
    x=y;
   }
   lane[c]=x*phonBlend_;
  }
  phonEnergy_+=envelopeAlpha_*(lane[0]*lane[0]+lane[1]*lane[1]-phonEnergy_);
  // Bound residual power to the aligned source envelope, then use its
  // power fraction for complementary upper-band attenuation. This is
  // a smoothed power budget, not exact instantaneous energy conservation.
  const float source=energyAt(at),fraction=source>1.e-12f?std::clamp(phonEnergy_/source,0.f,1.f):0.f;
  const float limit=std::sqrt(std::clamp(source/std::max(phonEnergy_,1.e-12f),0.f,1.f));
  l=limit*(lane[0]+lane[1]);r=limit*(lane[0]-lane[1]);mask=fraction;
 }
 #ifndef OPTIC_OFFLINE_DISABLE_SPECTRAL
 float midAt(double source)const noexcept{
  if(source<0.)return 0.f;
  const double at=std::min(source/envelopeStride_,double(clock_/envelopeStride_));const auto i=Index(at);const float f=float(at-i);
  const float a=midEnvelope_[std::size_t(i)&127],b=i>=clock_/envelopeStride_?a:midEnvelope_[std::size_t(i+1)&127];
  return a+(b-a)*f;
 }
 // One causal coherence probe per stable deep hop, not repeated YIN
 // at each cursor. Use the existing 40 ms diagnostic support and .76
 // normalized correlation criterion, but read backward lags so the
 // latest right boundary is clock-1. Preserve the complete observed
 // voiced support before an additive residual is eligible.
 bool sourceCoherence(bool& valid)const noexcept{
  valid=false;
  constexpr int cap=640;
  const double fs=sourceRate_/stride_;
  const int n=int(std::lround(.04*fs)),first=std::max(2,int(fs/1000.)),last=int(fs/60.);
  const Index start=clock_-Index(n)*stride_-1,begin=start-Index(last+1)*stride_;
  if(n<=0||n+last+1>cap||begin<0||begin<=clock_-Index(historySize_)+2)return false;
  valid=true;
  double ma=0.,mb=0.,aa=0.,bb=0.;
  for(int j=0;j<n;++j){const auto at=double(start+Index(j)*stride_);const float x=mono(at),y=mono(at,true);
   ma+=x;mb+=y;aa+=double(x)*x;bb+=double(y)*y;}
  const double inv=1./n;
  aa-=ma*ma*inv;bb-=mb*mb*inv;
  const bool side=bb>aa;if(side){aa=bb;ma=mb;}
  if(aa*inv<.000064)return false;
  std::array<float,cap> x;
  const int base=last+1;
  for(int j=0;j<n+base;++j)x[j]=mono(double(begin+Index(j)*stride_),side);
  double yy=0.,my=0.;
  for(int j=0;j<n;++j){const double v=x[base-first+j];yy+=v*v;my+=v;}
  double left=0.,mid=0.;
  for(int lag=first;lag<=last+1;++lag){
   double ab=0.;
   for(int j=0;j<n;++j)ab+=double(x[base+j])*x[base+j-lag];
   const double q=(ab-ma*my*inv)/std::sqrt(std::max(aa*(yy-my*my*inv),1.e-20));
   if(lag>=first+2&&mid>=.76&&mid>=left&&mid>q)return true;
   left=mid;mid=q;
   if(lag<=last){const double add=x[base-lag-1],remove=x[base-lag+n-1];yy+=add*add-remove*remove;my+=add-remove;}
  }
  return false;
 }
 static float residualWeight(float t)noexcept{const float a=4.f*t*(1.f-t);return a*a;}
 void residualBands(float l,float r,float& ml,float& mr,float& hl,float& hr)noexcept{
  const float input[2]={l,r};float mid[2],high[2];
  for(int c=0;c<2;++c){
   resLo1_[c]+=resLoA_*(input[c]-resLo1_[c]);const float lo=input[c]-resLo1_[c];
   resLo2_[c]+=resLoA_*(lo-resLo2_[c]);const float lower=lo-resLo2_[c];
   resHi1_[c]+=resHiA_*(input[c]-resHi1_[c]);const float hi=input[c]-resHi1_[c];
   resHi2_[c]+=resHiA_*(hi-resHi2_[c]);high[c]=hi-resHi2_[c];
   mid[c]=lower-high[c];
  }
  ml=mid[0];mr=mid[1];hl=high[0];hr=high[1];
 }
 // Estimate periodic support on the canonical OUTPUT time axis. Predict
 // this hop using the already selected read heads and existing causal
 // source history; no future sample or residual is fed back into splice.
 bool carrierHeadroom(float& budget)const noexcept{
  constexpr int cap=512;const double fs=sourceRate_/carrierStride_;
  const int n=int(std::lround(.04*fs)),first=std::max(2,int(fs/500.)),last=int(fs/30.);
  // Align preview to the decimation lattice even when hop is not an
  // integer multiple of stride (e.g. 44.1 kHz).
  const Index k=(clock_+carrierStride_-1)/carrierStride_;
  const int ahead=int((clock_+hop_-1)/carrierStride_-k+1),base=last+1;
  if(ahead<=0||n+base>cap||carrierFill_<n+base-ahead)return false;
  std::array<float,cap> x{},y{};double aa=0.,bb=0.,ma=0.,mb=0.;
  for(int j=0;j<n+base;++j){
   const int offset=j-(n+base-ahead);float a,b;
   if(offset<0){const auto at=std::size_t(k+offset)&511;a=carrierHistory_[0][at];b=carrierHistory_[1][at];}
   else{const double at=double((k+offset)*carrierStride_-clock_),t=at/(hop_-1);const float w=float(t*t*(3-2*t)),v=1-w;
    const float norm=1.f/std::sqrt(std::max(.5f,v*v+w*w+2*rho_*v*w));
    a=norm*(v*mono(old_+ratio_*at)+w*mono(next_+ratio_*at));
    b=norm*(v*mono(old_+ratio_*at,true)+w*mono(next_+ratio_*at,true));}
   x[j]=a;y[j]=b;if(j>=base){ma+=a;mb+=b;aa+=double(a)*a;bb+=double(b)*b;}
  }
  const double inv=1./n;aa-=ma*ma*inv;bb-=mb*mb*inv;
  if(bb>aa){aa=bb;ma=mb;std::copy_n(y.begin(),n+base,x.begin());}
  if(aa*inv<.000064)return false;
  double yy=0.,my=0.;for(int j=0;j<n;++j){const double v=x[base-first+j];yy+=v*v;my+=v;}
  double left=0.,mid=0.,best=0.;
  for(int lag=first;lag<=last+1;++lag){double ab=0.;for(int j=0;j<n;++j)ab+=double(x[base+j])*x[base+j-lag];
   const double q=(ab-ma*my*inv)/std::sqrt(std::max(aa*(yy-my*my*inv),1.e-20));
   if(lag>=first+2&&mid>=left&&mid>q)best=std::max(best,mid);
   left=mid;mid=q;
   if(lag<=last){const double add=x[base-lag-1],remove=x[base-lag+n-1];yy+=add*add-remove*remove;my+=add-remove;}
  }
  // For uncorrelated additive excitation R'=R*P/(P+N). Limit
  // the predicted noise power to keep the admitted periodic peak.
  if(best<.76)return false;
  budget=float(aa*inv*std::max(0.,best/.76-1.));return true;
 }
 void scheduleSpectral()noexcept{
  midGain_=highGain_=midApply_=highApply_=midTarget_=highTarget_=0.f;carrierBound_=false;carrierBudget_=0.f;
  if(target_<=.65){wetLoA_=float(-std::expm1(-2*Pi*900*ratio_/sourceRate_));
   wetHiA_=float(-std::expm1(-2*Pi*1800*ratio_/sourceRate_));}
  if(!(ratio_<=.65&&target_<=.65&&std::abs(ratio_-target_)<.005)){
   coherentHistory_=0;protectedUntil_=clock_;return;
  }
  bool valid=false;const bool coherent=sourceCoherence(valid);
  if(!valid){coherentHistory_=0;protectedUntil_=clock_;return;}
  coherentHistory_=std::min(coherentHistory_+hop_,delay_+hop_);
  if(coherent)protectedUntil_=clock_;
  const double nominal=double(clock_-delay_);
  if(coherentHistory_<delay_+hop_||nominal<protectedUntil_||brightSamples_<2*delay_||
     (grainValid_&&clock_+hop_>grainStart_&&clock_<=grainEnd_))return;
  // Disposable source-centered residual. Canonical splice, phase and
  // correlation stay untouched. Derive each band's gain from the
  // missing source power, never replace or attenuate canonical PCM.
  const double center=.5*(hop_-1),anchor=nominal+(1.-ratio_)*center;
  const int warm=int(std::ceil(sourceRate_*.004));
  if(anchor-ratio_*warm-R-2<=std::max(0.,double(clock_)-double(historySize_))||
     anchor+2.*hop_+R+2>=double(clock_))return;
  constexpr int points=8;
  double deficit[2]={},available[2]={};
  for(int j=0;j<points;++j){
   const float t=(j+.5f)/points,w=t*t*(3-2*t),v=1-w,g=residualWeight(t);
   const double at=t*(hop_-1);
   for(int k=0;k<2;++k){
    const auto energy=[&](double x){return k==0?midAt(x):brightAt(x);};
    const float x=energy(old_+ratio_*at),y=energy(next_+ratio_*at),r=rho_;
    const float base=(v*v*x+w*w*y+2*r*v*w*std::sqrt(std::max(0.f,x*y)))/
       std::max(.5f,v*v+w*w+2*r*v*w);
    deficit[k]+=energy(nominal+at)-base;
    available[k]+=g*g*energy(anchor+ratio_*at);
   }
  }
  const auto gain=[](double d,double e){return d>0.&&e>1.e-12?float(std::min(1.,std::sqrt(d/e))):0.f;};
  midGain_=gain(deficit[0],available[0]);highGain_=gain(deficit[1],available[1]);
  if(midGain_==0.f&&highGain_==0.f)return;
  carrierBound_=carrierHeadroom(carrierBudget_);
  // Warm both nested HP filters from existing history: 4 ms exceeds
  // seven time constants even at the lowest admitted ratio/cutoff.
  // Bounded extra work only on active correction hops, no long ring.
  resLoA_=float(-std::expm1(-2*Pi*900*ratio_/sourceRate_));
  resHiA_=float(-std::expm1(-2*Pi*1800*ratio_/sourceRate_));
  resLo1_={};resLo2_={};resHi1_={};resHi2_={};
  for(int j=warm;j>0;--j){float l,r,ml,mr,hl,hr;read(anchor-ratio_*j,l,r);residualBands(l,r,ml,mr,hl,hr);}
  residualSource_=anchor;
 }
 #endif
 void splice()noexcept{
  old_=next_;
  // Both heads run at ratio while the source clock advances at unity.
  // For an unbiased two-hop overlap, the mean cursor lead is (r-1)*H:
  // outgoing displacement (r-1)*H, incoming zero, plus in-hop drift.
  // Recenter the *search origin*, not the playback ratio or output delay.
  // First admit only stable high-but-suboctave upshifts. Deep periodic
  // holds/slips and isolated grains have a different coverage mechanism;
  // moderate M2x and exact octave controls retain the established path.
  const bool centered=ratio_>1.4142135623730951+1.e-8&&ratio_<1.85&&
    target_>1.4142135623730951+1.e-8&&target_<1.85&&std::abs(ratio_-target_)<.005;
  const double clockBias=centered?std::round((ratio_-1.)*hop_):0.;
  const double nominal=double(clock_-delay_)-clockBias;
  if(ratio_==1.&&target_==1.&&old_==nominal){next_=nominal;rho_=1;return;}
  if(!started_||clock_<delay_-search_){next_=nominal;rho_=1;return;}
  // Compare outgoing resampled continuation with candidate incoming
  // waveform at the same speed, over a bounded causal 6 ms support.
  const int n=std::min(128,span_/stride_);double aa=0,ma=0,ss=0,ms=0;
  std::array<float,128> sideRef{};
  for(int j=0;j<n;++j){const double at=old_+ratio_*j*stride_;const float v=mono(at),s=mono(at,true);
   reference_[j]=v;sideRef[j]=s;aa+=v*v;ma+=v;ss+=s*s;ms+=s;}
  aa-=ma*ma/n;ss-=ms*ms/n;
  // Stereo lanes share exactly one splice; avoid mid cancellation on
  // anti-phase or side-heavy input.
  const bool side=ss>aa;
  if(side){reference_=sideRef;aa=ss;ma=ms;}
  if(aa<1e-8){next_=nominal;rho_=0;period_=0;return;}
  auto score=[&](double x){double ab=0,bb=0,mb=0;for(int j=0;j<n;++j){const float v=mono(x+ratio_*j*stride_,side);ab+=reference_[j]*v;bb+=v*v;mb+=v;}
   ab-=ma*mb/n;bb-=mb*mb/n;
   return bb>1e-8?float(ab/std::sqrt(aa*bb)):0.f;};
  // Deep voice: preserve the resampled source phase until time drift
  // actually requires a cycle slip. The 8 ms hop is an analysis cadence,
  // not a compulsory source reset. On uncertain periodicity, keep the
  // established transformed WSOLA path, never inject unshifted speech.
  if(ratio_<=.65&&target_<=.65&&std::abs(ratio_-target_)<.005){
   const double measured=sourcePeriod(old_,side);
   if(measured>sourceRate_/180.&&measured<=sourceRate_/60.){
    period_=period_>0&&std::abs(measured-period_)<.2*period_?.6*measured+.4*period_:measured;
    const int cycles=int(std::floor((nominal-old_)/period_+.5));
    const double predicted=old_+cycles*period_;
    const double limit=search_+sourceRate_*.0025;
    const auto admissible=[&](double at){
     return std::abs(at-nominal)<=limit&&
      at+ratio_*span_+R+2<clock_&&
      at-R-2>double(clock_)-double(historySize_);
    };
    if(std::abs(cycles)<=2&&admissible(predicted)){
     if(cycles==0){next_=old_;rho_=1;++phaseHolds_;return;}
     // Refine only around the predicted equal-phase cycle. Do not search
     // the entire arbitrary timeline or widen the comparison window.
     const int width=std::max(1,int(period_*.12));
     double selected=predicted;float quality=score(predicted),rank=quality;
     const auto considerPhase=[&](double at){
      if(!admissible(at))return;
      const float q=score(at),value=q-.025f*float(std::abs(at-predicted)/width);
      if(value>rank){selected=at;quality=q;rank=value;}
     };
     for(int d=-width;d<=width;d+=stride_)considerPhase(predicted+d);
     const double coarse=selected;
     for(int d=-stride_;d<=stride_;++d)considerPhase(coarse+d);
     if(quality>=.65f){next_=selected;rho_=std::clamp(quality,0.f,1.f);++phaseSlips_;return;}
    }
   }else period_=0.;
  }else period_=0.;
  int best=0;float q=score(nominal),merit=q;
  auto consider=[&](int d){const float s=score(nominal+d);const float rank=s-.025f*float(std::abs(d))/search_;
   if(rank>merit){merit=rank;q=s;best=d;}};
  for(int d=-search_;d<=search_;d+=coarse_)consider(d);
  const int mid=best;for(int d=std::max(-search_,mid-coarse_);d<=std::min(search_,mid+coarse_);++d)consider(d);
  // Weak similarity is not permission to return raw voice. Both reads
  // always have the requested speed. Prefer the nominal source clock
  // on noise/attacks rather than jumping to accidental matches.
  if(q<.52f){best=0;q=score(nominal);}
  // On weakly periodic attacks, waveform correlation alone may choose
  // an unrelated part of the source with similar sign patterns. Compare
  // the predicted overlap energy contour with the nominal source clock.
  // All samples still pass through the requested varispeed renderer.
  if(q<.50f){
   constexpr int points=6;
   std::array<float,points> wanted{},outgoing{},weights{};
   float lo=1.e9f,hi=0.f,oldLo=1.e9f,oldHi=0.f;
   for(int j=0;j<points;++j){
    const float t=(j+.5f)/points;const double at=t*hop_;
    wanted[j]=energyAt(nominal+at);outgoing[j]=energyAt(old_+ratio_*at);
    weights[j]=t*t*(3-2*t);
    lo=std::min(lo,wanted[j]);hi=std::max(hi,wanted[j]);
    oldLo=std::min(oldLo,outgoing[j]);oldHi=std::max(oldHi,outgoing[j]);
   }
   // Restrict to a sharp onset/offset against an almost silent floor.
   // Moderate vowel/voiced-consonant envelope movement is not a transient.
   if(std::max(hi,oldHi)>1.e-5f&&hi>25*std::max(lo,1.e-8f)&&oldHi>20*std::max(oldLo,1.e-8f)){
    auto mismatch=[&](double x,float similarity){
     float error=0,energy=0;
     for(int j=0;j<points;++j){
      const float w=weights[j],v=1-w;const double at=(j+.5)*hop_/points;
      const float a=outgoing[j],b=energyAt(x+ratio_*at);
      const float r=std::clamp(similarity,0.f,1.f);
      const float predicted=(v*v*a+w*w*b+2*r*v*w*std::sqrt(std::max(0.f,a*b)))/std::max(.5f,v*v+w*w+2*r*v*w);
      error+=std::abs(predicted-wanted[j]);energy+=predicted+wanted[j];
     }
     return error/std::max(energy,1.e-10f);
    };
    const float initial=mismatch(nominal+best,q);
    int chosen=best;float chosenQ=q,chosenCost=initial,rank=initial-.15f*q;
    auto envelopeConsider=[&](int d){
     const float corr=score(nominal+d),cost=mismatch(nominal+d,corr);
     const float value=cost-.15f*corr+.035f*float(std::abs(d))/search_;
     if(value<rank){rank=value;chosen=d;chosenQ=corr;chosenCost=cost;}
    };
    for(int d=-search_;d<=search_;d+=coarse_)envelopeConsider(d);
    const int center=chosen;
    for(int d=std::max(-search_,center-coarse_);d<=std::min(search_,center+coarse_);++d)envelopeConsider(d);
    if(chosenCost+.22f<initial&&chosenQ>=q-.12f){best=chosen;q=chosenQ;}
   }
  }
  // Connected unvoiced consonants: match the high-band temporal contour
  // of the actual overlap to the source timeline. Restrict to the
  // nonperiodic deep-downshift fallback (never touch admitted phase slips).
  // No extra read head, lookahead, dry PCM or gain boost.
  if(ratio_<=.65&&target_<=.65&&std::abs(ratio_-target_)<.005&&period_==0.&&q<.50f&&
     brightSamples_>=2*delay_&&(!grainValid_||clock_+hop_<=grainStart_||clock_>grainEnd_)){
   constexpr int points=8;
   std::array<float,points> wanted{},outgoing{},weight{};
   float hi=0,lo=1.e9f,sum=0,total=0;
   for(int j=0;j<points;++j){
    const float t=(j+.5f)/points;const double at=t*hop_;
    wanted[j]=brightAt(nominal+at);outgoing[j]=brightAt(old_+ratio_*at);
    weight[j]=t*t*(3-2*t);hi=std::max(hi,wanted[j]);lo=std::min(lo,wanted[j]);
    sum+=wanted[j];total+=energyAt(nominal+at);
   }
   if(hi>1.e-7f&&hi>4*std::max(lo,1.e-9f)&&sum>.045f*std::max(total,1.e-9f)){
    auto mismatch=[&](double anchor,float correlation){
     const float r=std::clamp(correlation,0.f,1.f);float e=0,normalizer=0;
     for(int j=0;j<points;++j){
      const float w=weight[j],v=1-w;
      const float a=outgoing[j],b=brightAt(anchor+ratio_*(j+.5)*hop_/points);
      const float predicted=(v*v*a+w*w*b+2*r*v*w*std::sqrt(std::max(0.f,a*b)))/std::max(.5f,v*v+w*w+2*r*v*w);
      e+=std::abs(predicted-wanted[j]);normalizer+=predicted+wanted[j];
     }
     return e/std::max(normalizer,1.e-10f);
    };
    const float initial=mismatch(nominal+best,q);
    int chosen=best;float chosenQ=q,chosenCost=initial,rank=initial;
    // Mid-hop alignment compensates the slower cursor. Search nine
    // bounded anchors spanning +/-2ms around that center.
    const int center=int(std::lround((1.-ratio_)*hop_*.5));
    const int step=std::max(1,int(std::lround(sourceRate_*.0005)));
    for(int j=-4;j<=4;++j){
     const int d=std::clamp(center+j*step,-search_,search_);
     const float corr=score(nominal+d);
     if(corr<q-.12f)continue;
     const float cost=mismatch(nominal+d,corr),value=cost+.025f*float(std::abs(d))/search_;
     if(value<rank){chosen=d;chosenQ=corr;chosenCost=cost;rank=value;}
    }
    if(chosen!=best&&chosenCost+.12f<initial){best=chosen;q=chosenQ;++consonantAnchors_;}
   }
  }
  // Expressive upshift: a fast read head can skip a vocal burst.
  // Reuse source contour and overlap weights. Keep periodic and deep
  // phase paths intact; consider only severe temporal mismatch.
  // Never override an admitted periodic splice (q>=.52). The broad
  // moderate-correlation trial improved laughter but regressed speech.
  // Admit moderate shifts only (up to +6 semitones). Larger read-speed
  // excursions are not yet qualified for this temporal steering.
  constexpr double maxExpressiveRatio=1.4142135623730951;
  if(ratio_>1.1&&ratio_<=maxExpressiveRatio+1.e-8&&target_<=maxExpressiveRatio+1.e-8&&
     std::abs(ratio_-target_)<.005&&q<.50f){
   constexpr int points=6;
   std::array<float,points> wanted{},outgoing{},weight{};
   float hi=0,lo=1.e9f;
   for(int j=0;j<points;++j){
    const float t=(j+.5f)/points;
    wanted[j]=energyAt(nominal+t*hop_);
    outgoing[j]=energyAt(old_+ratio_*t*hop_);
    weight[j]=t*t*(3-2*t);
    hi=std::max(hi,wanted[j]);lo=std::min(lo,wanted[j]);
   }
   if(hi>1.e-5f&&hi>6*std::max(lo,1.e-8f)){
    const auto cost=[&](double at,float corr){
     const float r=std::clamp(corr,0.f,1.f);float error=0,energy=0;
     for(int j=0;j<points;++j){
      const float w=weight[j],v=1-w,a=outgoing[j];
      const float b=energyAt(at+ratio_*(j+.5)*hop_/points);
      const float predicted=(v*v*a+w*w*b+2*r*v*w*std::sqrt(std::max(0.f,a*b)))/std::max(.5f,v*v+w*w+2*r*v*w);
      error+=std::abs(predicted-wanted[j]);energy+=predicted+wanted[j];
     }
     return error/std::max(energy,1.e-10f);
    };
    const float initial=cost(nominal+best,q);
    if(initial>.35f){
     int selected=best;float selectedQ=q,selectedCost=initial,rank=initial;
     const int center=int(std::lround((1.-ratio_)*hop_*.5));
     const int step=std::max(1,int(std::lround(sourceRate_*.001)));
     for(int j=-3;j<=3;++j){
      const int d=std::clamp(center+j*step,-search_,search_);
      const float c=score(nominal+d);
      if(c<q-.10f)continue;
      const float e=cost(nominal+d,c),value=e+.025f*float(std::abs(d))/search_;
      if(value<rank){selected=d;selectedQ=c;selectedCost=e;rank=value;}
     }
     if(selectedCost+.12f<initial){best=selected;q=selectedQ;}
    }
   }
  }
  double offset=best;
  // Fractional phase alignment only for strongly periodic pitch-up.
  // The low-register downshift experiment had a purity regression;
  // leave its established integer search intact.
  if(ratio_>1.0001&&q>=.98f&&best>-search_&&best<search_){
   const float a=score(nominal+best-1),b=score(nominal+best),c=score(nominal+best+1);
   const float curvature=a-2*b+c;
   if(curvature<-1e-8f){
    const double delta=std::clamp(.5*double(a-c)/curvature,-1.,1.);
    const double candidate=std::clamp(double(best)+delta,-double(search_),double(search_));
    const float refined=score(nominal+candidate);
    if(refined>=q){offset=candidate;q=refined;}
   }
  }
  next_=nominal+offset;rho_=std::clamp(q,0.f,1.f);
 }
public:
 bool prepare(double rate)noexcept{
  ready_=false;if(!std::isfinite(rate)||rate<32000||rate>192000)return false;
  hop_=int(std::lround(rate*.008));delay_=int(std::lround(rate*.032));search_=int(std::lround(rate*.009));span_=int(std::lround(rate*.006));
  coarse_=std::max(1,int(std::lround(rate*.00025)));stride_=std::max(1,int(std::lround(rate/8000.)));
  // At a splice: old continuation may reach nominal + search + (2-1)*hop + 2*span.
  const auto size=historyCapacity(std::size_t(2*delay_+R+1));
  if(delay_<=search_+hop_+2*span_+R+2||size>MaxSize)return false;
  // The 2*delay bound covers the oldest possible read at ratio 0.5:
  // delay + search + 2*(1-0.5)*hop + FIR radius. Reprepare replaces
  // storage rather than retaining the maximum sample-rate allocation.
  if(size<=std::size_t(delay_+search_+hop_+R+2))return false;
  try{
   std::array<std::unique_ptr<float[]>,2> nextRing;
   for(auto& x:nextRing)x=std::make_unique<float[]>(size);
   auto mid=std::make_unique<float[]>(size),side=std::make_unique<float[]>(size);
   ring_=std::move(nextRing);mono_=std::move(mid);side_=std::move(side);
  }catch(...){return false;}
  historySize_=size;historyMask_=size-1;envelope_.fill(0);
  envelopeState_=0;envelopeClock_=0;envelopeStride_=std::max(1,int(std::lround(rate/2000.)));
  envelopeAlpha_=float(-std::expm1(-1./(rate*.0015)));
  brightPole_=float(-std::expm1(-2*Pi*1800/rate));brightLo1_={};brightLo2_={};brightEnvelope_.fill(0);brightState_=0;brightSamples_=0;consonantAnchors_=0;
  eventA_=float(-std::expm1(-1./(rate*.00035)));
  quietMin_=int(std::ceil(rate*.010/envelopeStride_));eventMax_=int(std::ceil(rate*.009/envelopeStride_));tailMin_=int(std::ceil(rate*.003/envelopeStride_));
  eventEnergy_=eventPeak_=0;quiet_=eventLength_=eventTail_=0;eventActive_=grainValid_=false;grainRatio_=1.;
  #ifndef OPTIC_OFFLINE_DISABLE_SPECTRAL
  midEnvelope_.fill(0.f);midLo1_={};midLo2_={};midState_=0.f;
  midPole_=float(-std::expm1(-2*Pi*900/rate));
  resLo1_={};resLo2_={};resHi1_={};resHi2_={};midGain_=highGain_=0.f;
  residualSource_=0.;protectedUntil_=0;coherentHistory_=0;
  wetLo1_={};wetLo2_={};wetHi1_={};wetHi2_={};wetMid_=wetHigh_=0.f;
  carrierHistory_={};carrierStride_=std::max(1,int(std::lround(rate/4000.)));carrierFill_=0;carrierBound_=false;carrierBudget_=0.f;
  midApply_=highApply_=midTarget_=highTarget_=0.f;
  #endif
  for(int c=0;c<C;++c)for(int p=0;p<=P;++p){const double cutoff=.94*(1.-.5*c/(C-1)),frac=double(p)/P;double sum=0;
   float* dst=table_.data()+(c*(P+1)+p)*T;
   for(int j=0;j<T;++j){const double x=j-R+1-frac;const double w=std::abs(x)>=R?0.:(std::abs(x)<1e-12?cutoff:std::sin(Pi*cutoff*x)/(Pi*x))*(.42+.5*std::cos(Pi*x/R)+.08*std::cos(2*Pi*x/R));dst[j]=float(w);sum+=w;}
   for(int j=0;j<T;++j)dst[j]/=float(sum);
  }
  phonStates_={};phonPeriod_={};phonPrevious_={};phonNoise_={};phonPreviousNoise_={};phonTarget_=phonBlend_=phonEnergy_=0.f;
  phonAlpha_=float(-std::expm1(-1./(rate*.006)));
  for(int j=0;j<2;++j){const double q=j==0?.541196100146197:1.306562964876377;
   const double w=2*Pi*1800/rate,c=std::cos(w),a=std::sin(w)/(2*q),b=(1+c)/(2*(1+a));
   phonFilters_[j]={float(b),float(-2*b),float(b),float(-2*c/(1+a)),float((1-a)/(1+a))};
  }
  sourceRate_=rate;period_=0;phaseHolds_=phaseSlips_=0;
  ratio_=target_=1;alpha_=-std::expm1(-1./(rate*.012));clock_=phase_=0;old_=next_=-delay_;rho_=1;fault_=started_=false;ready_=true;return true;
 }
 int latencySamples()const noexcept{return ready_?delay_:0;}
 std::size_t storageBytes()const noexcept{return sizeof(WaveVoice)+4*historySize_*sizeof(float);}
 bool faulted()const noexcept{return fault_;}
 std::uint64_t phaseHolds()const noexcept{return phaseHolds_;}
 std::uint64_t phaseSlips()const noexcept{return phaseSlips_;}
 std::uint64_t consonantAnchors()const noexcept{return consonantAnchors_;}
 void set(float semitones)noexcept{if(!std::isfinite(semitones))return;target_=std::exp2(std::clamp(double(semitones),-12.,12.)/12.);if(!started_)ratio_=target_;}
 void setPhonetic(float amount)noexcept{
  if(!std::isfinite(amount))return;
  phonTarget_=std::clamp(amount,0.f,1.f);if(!started_)phonBlend_=phonTarget_;
 }
 void process(float* l,float* r,int n,float* phonL=nullptr,float* phonR=nullptr,float* phonMask=nullptr)noexcept{
  if(!ready_||!l||!r||n<=0)return;
  for(int i=0;i<n;++i){
   const auto slot=std::size_t(clock_)&historyMask_;ring_[0][slot]=l[i];ring_[1][slot]=r[i];mono_[slot]=.5f*(l[i]+r[i]);side_[slot]=.5f*(l[i]-r[i]);
   envelopeState_+=envelopeAlpha_*(.5f*(l[i]*l[i]+r[i]*r[i])-envelopeState_);
   if(envelopeClock_==0)envelope_[std::size_t(clock_/envelopeStride_)&511]=envelopeState_;
   // Skip the extra analysis entirely on neutral/upshift characters.
   // A new deep mode must refill a valid history before steering.
   if(target_<=.65){
    const float source[2]={l[i],r[i]};float high=0;
    #ifndef OPTIC_OFFLINE_DISABLE_SPECTRAL
    float middle=0;
    #endif
    for(int c=0;c<2;++c){
     brightLo1_[c]+=brightPole_*(source[c]-brightLo1_[c]);const float h=source[c]-brightLo1_[c];
     brightLo2_[c]+=brightPole_*(h-brightLo2_[c]);const float z=h-brightLo2_[c];high+=.5f*z*z;
     #ifndef OPTIC_OFFLINE_DISABLE_SPECTRAL
     midLo1_[c]+=midPole_*(source[c]-midLo1_[c]);const float lo=source[c]-midLo1_[c];
     midLo2_[c]+=midPole_*(lo-midLo2_[c]);const float mid=lo-midLo2_[c]-z;middle+=.5f*mid*mid;
     #endif
    }
    #ifndef OPTIC_OFFLINE_DISABLE_SPECTRAL
    midState_+=envelopeAlpha_*(middle-midState_);
    if(envelopeClock_==0)midEnvelope_[std::size_t(clock_/envelopeStride_)&127]=midState_;
    #endif
    brightState_+=envelopeAlpha_*(high-brightState_);
    brightSamples_=std::min(brightSamples_+1,2*delay_);
    if(envelopeClock_==0)brightEnvelope_[std::size_t(clock_/envelopeStride_)&511]=brightState_;
   }else if(brightSamples_!=0){brightSamples_=0;brightLo1_={};brightLo2_={};brightState_=0;
    #ifndef OPTIC_OFFLINE_DISABLE_SPECTRAL
    midLo1_={};midLo2_={};midState_=0;coherentHistory_=0;protectedUntil_=clock_;
    wetLo1_={};wetLo2_={};wetHi1_={};wetHi2_={};wetMid_=wetHigh_=0.f;carrierFill_=0;
    #endif
   }
   observeEvent(l[i],r[i]);
   if(++envelopeClock_>=envelopeStride_)envelopeClock_=0;
   if(phase_==0){splice();
    #ifndef OPTIC_OFFLINE_DISABLE_SPECTRAL
    scheduleSpectral();
    #endif
    if(phonTarget_>0.f||phonBlend_>0.f)schedulePhonetic();
    started_=true;}
   // Complementary smooth crossfade, with correlation-aware energy
   // normalization for uncorrelated material. Never sum dry implicitly.
   const float t=float(phase_)/float(hop_-1);const float w=t*t*(3-2*t),v=1-w;
   const double nominal=double(clock_-delay_);
   if(ratio_==1.&&target_==1.&&old_==nominal&&next_==nominal){
    // Exact sample-domain unity, including history during neutral operation.
    // No filtering, correlation or interpolator needed.
    l[i]=fault_?0.f:raw(0,clock_-delay_);r[i]=fault_?0.f:raw(1,clock_-delay_);
   }else{
    float a=0,b=0,c=0,d=0;
    if(old_==next_&&rho_==1.f){read(old_,a,b);l[i]=fault_?0.f:a;r[i]=fault_?0.f:b;}
    else{
     if(v!=0.f)read(old_,a,b);
     if(w!=0.f)read(next_,c,d);
     const float norm=1.f/std::sqrt(std::max(.5f,v*v+w*w+2*rho_*v*w));
     l[i]=fault_?0.f:norm*(v*a+w*c);r[i]=fault_?0.f:norm*(v*b+w*d);
    }
   }
   #ifdef ARSONMIX_OPTIC_TRACE_SAMPLE
   double traceGrainSource=0.,traceBurstSource=0.;float traceGrainWeight=0.f,traceBurstWeight=0.f;
   #endif
   #ifndef OPTIC_OFFLINE_DISABLE_SPECTRAL
   if(target_<=.65){
    if(clock_%carrierStride_==0){const auto at=std::size_t(clock_/carrierStride_)&511;carrierHistory_[0][at]=.5f*(l[i]+r[i]);carrierHistory_[1][at]=.5f*(l[i]-r[i]);carrierFill_=std::min(512,carrierFill_+1);}
    const float x[2]={l[i],r[i]};float me=0.f,he=0.f;
    for(int c=0;c<2;++c){
     wetLo1_[c]+=wetLoA_*(x[c]-wetLo1_[c]);const float lo=x[c]-wetLo1_[c];
     wetLo2_[c]+=wetLoA_*(lo-wetLo2_[c]);const float low=lo-wetLo2_[c];
     wetHi1_[c]+=wetHiA_*(x[c]-wetHi1_[c]);const float hi=x[c]-wetHi1_[c];
     wetHi2_[c]+=wetHiA_*(hi-wetHi2_[c]);const float high=hi-wetHi2_[c];
     me+=.5f*(low-high)*(low-high);he+=.5f*high*high;
    }
    wetMid_+=envelopeAlpha_*(me-wetMid_);wetHigh_+=envelopeAlpha_*(he-wetHigh_);
   }
   if(midGain_>0.f||highGain_>0.f){
    if(envelopeClock_==1||phase_==0){
     const auto bounded=[](float want,float have,float available,float limit){return std::min(limit,std::sqrt(std::clamp((want-have)/std::max(available,1.e-12f),0.f,1.f)));};
     midTarget_=bounded(midAt(nominal),wetMid_,midAt(residualSource_),midGain_);
     highTarget_=bounded(brightAt(nominal),wetHigh_,brightAt(residualSource_),highGain_);
     if(carrierBound_){
      const float m=midTarget_*std::sqrt(std::max(0.f,midAt(residualSource_))),h=highTarget_*std::sqrt(std::max(0.f,brightAt(residualSource_)));
      const float sum=m+h;if(sum*sum>carrierBudget_){const float scale=std::sqrt(carrierBudget_)/sum;midTarget_*=scale;highTarget_*=scale;}
     }
    }
    midApply_+=envelopeAlpha_*(midTarget_-midApply_);highApply_+=envelopeAlpha_*(highTarget_-highApply_);
    float bl,br,ml,mr,hl,hr;read(residualSource_,bl,br);residualBands(bl,br,ml,mr,hl,hr);
    const float g=residualWeight(t);
    l[i]+=g*(midApply_*ml+highApply_*hl);r[i]+=g*(midApply_*mr+highApply_*hr);
    #ifdef ARSONMIX_OPTIC_TRACE_SAMPLE
    traceBurstSource=residualSource_;traceBurstWeight=g*std::max(midApply_,highApply_);
    #endif
    residualSource_+=ratio_;
   }
   #endif
   // Existing isolated grain remains the final, higher-priority layer.
   if(grainValid_){
    if(clock_>grainEnd_)grainValid_=false;
    else if(clock_>=grainStart_){
     // Single resampled grain at a fixed center, with energy compensation
     // for duration dilation. Crossfade only between transformed signals.
     const double source=double(grainCenter_-delay_)+grainRatio_*double(clock_-grainCenter_);
     float gl=0,gr=0;read(source,gl,gr);
     const float edge=float(std::min(clock_-grainStart_,grainEnd_-clock_));
     const float t=std::clamp(edge/float(std::max(1,hop_/4)),0.f,1.f);
     const float w=t*t*(3-2*t)*float(std::clamp((.70-ratio_)/.05,0.,1.));
     #ifdef ARSONMIX_OPTIC_TRACE_SAMPLE
     traceGrainSource=source;traceGrainWeight=w;
     #endif
     const float gain=float(std::sqrt(grainRatio_));
     l[i]+=w*(gain*gl-l[i]);r[i]+=w*(gain*gr-r[i]);
    }
   }
   #ifdef ARSONMIX_OPTIC_TRACE_SAMPLE
   ARSONMIX_OPTIC_TRACE_SAMPLE(clock_,old_,next_,v,w,ratio_,rho_,period_,phaseHolds_,phaseSlips_,traceGrainSource,traceGrainWeight,traceBurstSource,traceBurstWeight,l[i],r[i]);
   #endif
   if(phonL&&phonR&&phonMask){
    if(phonTarget_>0.f||phonBlend_>0.f)renderPhonetic(w,phonL[i],phonR[i],phonMask[i]);
    else phonL[i]=phonR[i]=phonMask[i]=0.f;
   }
   old_+=ratio_;next_+=ratio_;ratio_+=alpha_*(target_-ratio_);
   if(std::abs(target_-ratio_)<1e-8)ratio_=target_;
   ++clock_;if(++phase_==hop_)phase_=0;
  }
 }
};
} // namespace arsonmix::optic
