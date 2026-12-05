// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/builtin_fx/optic/OpticFormantShape.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <cstdint>
#include <vector>
using arsonmix::optic::FormantShape;
constexpr double rate=48000.,pi=3.14159265358979323846;
struct Resonator{
 double r,c,y1=0,y2=0;
 Resonator(double hz,double bw):r(std::exp(-pi*bw/rate)),c(2*r*std::cos(2*pi*hz/rate)){}
 double process(double x){const double y=(1-r)*x+c*y1-r*r*y2;y2=y1;y1=y;return y;}
};
static double amplitude(const std::vector<float>& x,double hz){
 double i=0,q=0;for(size_t n=48000;n<x.size();++n){i+=x[n]*std::cos(2*pi*hz*n/rate);q+=x[n]*std::sin(2*pi*hz*n/rate);}return std::hypot(i,q);
}
int main(){
 for(double sr:{32000.,44100.,48000.,96000.,192000.}){
  FormantShape f;assert(f.prepare(sr));f.set(0,0);
  for(int i=0;i<20000;++i){const float a=float(.2*std::sin(i*.17)),b=-.5f*a;float l=a,r=b;f.process(a,b,l,r);assert(l==a&&r==b);}
 }
 // Isolate envelope correction: a source vocal-tract model with F1/F2
 // 1000/2400 Hz and a coupled octave-down model with 500/1200 Hz.
 // Source and wet share deterministic harmonic excitation (100/50 Hz).
 FormantShape f;assert(f.prepare(rate));f.set(-12,-4.32f);
 Resonator s1(1000,180),s2(2400,240),w1(500,90),w2(1200,120);
 std::vector<float> base(96000),out(base.size());
 for(size_t i=0;i<base.size();++i){
  const double src=s2.process(s1.process(i%480==0?1.:0.));
  const float wet=float(w2.process(w1.process(i%960==0?1.:0.)));
  float l=wet,r=-wet;f.process(float(src),float(src),l,r);
  assert(std::isfinite(l)&&std::isfinite(r)&&std::abs(l+r)<1.e-6);
  base[i]=wet;out[i]=l;
 }
 // Desired first formant ~779 Hz. Measure relative harmonic energy at
 // 750/800 vs 500 Hz; this is a direction test, not exact relocation.
 const double before=(amplitude(base,750)+amplitude(base,800))/amplitude(base,500);
 const double after=(amplitude(out,750)+amplitude(out,800))/amplitude(out,500);
 std::cout<<"formant_direction "<<before<<" "<<after<<std::endl;
 assert(after>before*1.01);
}
