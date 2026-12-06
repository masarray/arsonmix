// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "OpticLiquidLight.h"
#include <juce_gui_basics/juce_gui_basics.h>
namespace armix::builtin_fx::optic_v22 {
// Exact Figma palette and central core width; native layered strokes
// approximate optical blur without per-frame raster/filter surfaces.
inline juce::ColourGradient liquidGradient(float alpha,float pearl=0.f) {
 using juce::Colour;
 const auto c=[&](std::uint32_t rgb,float a=1.f){return Colour(0xff000000u|rgb).interpolatedWith(juce::Colours::white,pearl).withAlpha(alpha*a);};
 juce::ColourGradient g(c(0x397dfa,.08f),250.f,132.f,c(0x7957c8,.06f),740.f,132.f,false);
 g.addColour(.23,c(0x39c8ff));g.addColour(.43,c(0x88f7f5));g.addColour(.60,c(0xfff0c7));g.addColour(.78,c(0xd6a1ff));
 return g;
}
inline void paintLiquidLight(juce::Graphics& g,const arsonmix::optic::visual::Motion& model) {
 namespace v=arsonmix::optic::visual;
 if(!model.active())return;
 juce::Graphics::ScopedSaveState save(g);
 if(!g.reduceClipRegion(250,78,490,108))return;
 const auto data=model.geometry();
 const float emission=std::clamp(data.energy*1.45f,0.f,1.f);
 std::array<juce::Path,v::ribbons> paths;
 const auto x=[](int i){return 250.f+490.f*float(i)/float(v::points-1);};
 const auto y=[&](int j,int i){return 78.f+data.y[std::size_t(j)][std::size_t(i)];};
 for(int j=0;j<v::ribbons;++j){auto& p=paths[std::size_t(j)];p.startNewSubPath(x(0),y(j,0));for(int k=1;k<v::points;++k)p.lineTo(x(k),y(j,k));}
 g.setGradientFill(liquidGradient(.065f*emission));
 for(int j=0;j<v::ribbons-1;++j){
  juce::Path p;p.startNewSubPath(x(0),y(j,0));
  for(int k=1;k<v::points;++k)p.lineTo(x(k),y(j,k));
  for(int k=v::points-1;k>=0;--k)p.lineTo(x(k),y(j+1,k));
  p.closeSubPath();g.fillPath(p);
 }
 const auto stroke=[&](const juce::Path& p,float width){g.strokePath(p,juce::PathStrokeType(width,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));};
 // Draw every halo behind all bright filaments; shared dynamic geometry.
 constexpr float widths[]{22.f,17.f,9.5f,4.8f},alphas[]{.018f,.044f,.12f,.32f};
 for(int pass=0;pass<4;++pass){g.setGradientFill(liquidGradient(alphas[pass]*emission));for(const auto& p:paths)stroke(p,widths[pass]*(.55f+.45f*emission));}
 g.setGradientFill(liquidGradient(.92f*emission));
 for(int j=0;j<v::ribbons;++j){const float core=2.1f+.4f*float(2-std::abs(j-2));stroke(paths[std::size_t(j)],core*(.68f+.32f*emission));}
 g.setGradientFill(liquidGradient(.78f*emission,.55f));stroke(paths[2],1.2f);
}
} // namespace armix::builtin_fx::optic_v22
