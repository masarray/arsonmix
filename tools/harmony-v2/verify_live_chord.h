// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/builtin_fx/harmony_v2/HarmonyLiveRenderer.h"
#include <cmath>
#include <memory>
#include <numbers>
#include <vector>
namespace arsonmix::harmony_v2 {
static constexpr double hzC4=261.6255653006;
inline bool verifyLiveChordPCM(){
 constexpr int sr=48000,n=96000;
 auto h=std::make_unique<HarmonyLiveRenderer>();
 Controls c;c.mode=Mode::harmony;c.key=0;c.scale=Scale::major;c.voices=2;c.mix=.5f;
 if(!h->prepare(sr)||!h->setControls(c)||h->latencySamples()!=0)return false;
 std::vector<float> lead(n),l(n),r(n);
 for(int i=0;i<n;++i){const auto a=2.*std::numbers::pi*hzC4*double(i)/sr;
  lead[i]=float(.18*std::sin(a)+.09*std::sin(2*a)+.04*std::sin(3*a));}
 const auto render=[&](){l=lead;r=lead;for(int i=0;i<n;i+=128)
  h->process(l.data()+i,r.data()+i,std::min(128,n-i));};
 const auto note=[&](unsigned i){return std::log2(h->voiceRatios()[i]*h->trackedHz()/440.f)*12.f+69.f;};
 const auto peak=[&](int midi){const auto f=440.*std::exp2(double(midi-69)/12.);
  double x=0,y=0;for(int i=n-sr;i<n;++i){const double a=2.*std::numbers::pi*f*double(i)/sr;
   const double w=.5*(1.-std::cos(2.*std::numbers::pi*double(i-n+sr)/sr));
   const double s=(.5*(l[i]+r[i])-lead[i])*w;x+=std::cos(a)*s;y+=std::sin(a)*s;}
  return std::sqrt(x*x+y*y);};
 const auto near=[&](unsigned role,int expected){return std::abs(note(role)-expected)<.35f;};
 h->setMusicGuide(0,Scale::major,0,0);render();
 if(h->musicalAnchor()!=60||!near(0,64)||!near(1,67)||peak(64)<1.||peak(67)<1.)return false;
 h->setMusicGuide(0,Scale::major,9,1);render();
 if(h->musicalAnchor()!=60||!near(0,64)||!near(1,69)||peak(64)<1.||peak(69)<2.*peak(67))return false;
 h->setMusicGuide(-1,Scale::major,-1,-1);render();
 if(h->musicalAnchor()!=60||!near(0,64)||!near(1,67))return false;
 // Guide seventh is audibly rendered; not just a detected label. With G4
 // held over G7, F4 is a distinct lower backing voice, then resolves to a
 // C-triad tone without changing the singer's anchor.
 c.voices=3;
 if(!h->prepare(sr)||!h->setControls(c))return false;
 for(int i=0;i<n;++i){const auto a=2.*std::numbers::pi*391.9954359817*double(i)/sr;
  lead[i]=float(.18*std::sin(a)+.09*std::sin(2*a)+.04*std::sin(3*a));}
 h->setMusicGuide(0,Scale::major,7,0,10);render();
 if(h->musicalAnchor()!=67||!near(0,71)||!near(1,74)||!near(2,65)||peak(65)<1.)return false;
 h->setMusicGuide(0,Scale::major,0,0);render();
 if(h->musicalAnchor()!=67||!near(2,64)||peak(64)<1.||peak(64)<2.*peak(65))return false;

 c.mix=0.f;if(!h->setControls(c))return false;
 for(int i=0;i<5;++i)render(); // allow the existing wet-gain smoother to approach zero
 double maxdiff=0;for(int i=0;i<n;++i)maxdiff=std::max(maxdiff,double(std::abs(l[i]-lead[i])+std::abs(r[i]-lead[i])));
 if(maxdiff>1.e-6)return false;
 if(!h->prepare(sr)||!h->setControls(c))return false;
 h->setMusicGuide(0,Scale::major,9,1);render();
 if(l!=lead||r!=lead)return false;
 return true;
}
} // namespace arsonmix::harmony_v2
