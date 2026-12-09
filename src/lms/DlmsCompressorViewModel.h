// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DlmsWorkspaceLayout.h"
#include "../../engine/lms/CompressorGrTelemetry.h"

namespace armix::lms::ui {
// Figma 620:12994, 620:12562, 620:12053, 659:10542.
// All painting and hit testing share this geometry; no accepted DSP state.
struct CompressorLayout {
    Rect graph{}, bay{}, meter{}, led{}, history{}, slope{}, toggle{}, link{}, close{};
    std::array<Rect,6> knobs{}, values{};
    int rows=0;
    bool fits=false;
};
constexpr CompressorLayout compressorLayout(int w,int h) noexcept {
    CompressorLayout g;
    if(w<528||h<330)return g;
    g.fits=true;
    const int bayW=w<700?218:w>=1008?274:238;
    const int bh=h-76,gw=w-28-bayW,gh=w<700?86:w>=1008?76:96;
    g.graph={10,42,gw,bh};g.bay={gw+18,42,bayW,bh};
    g.meter={w-61,48,44,bh-12};
    g.rows=std::clamp((g.meter.h-42+7)/14,1,24);
    const int ledH=g.rows*14-2;
    g.led={g.meter.x+5,g.meter.y+(g.meter.h-ledH)/2,10,ledH};
    g.history={44,65,gw-49,gh-40};g.slope={44,42+gh+26,gw-49,bh-gh-47};
    g.toggle={w-261,4,110,25};g.link={w-145,4,100,25};g.close={w-39,1,30,28};
    const int cw=(bayW-70)/2;
    const int step=(bh-12-79)/2;
    for(int i=0;i<6;++i){
        const int x=g.bay.x+7+(i%2)*(cw+4),y=48+(i/2)*step;
        g.knobs[i]={x,y,cw,79};g.values[i]={x+4,y+56,cw-8,21};
    }
    return g;
}
inline int compressorLedSteps(float gr,int rows) noexcept {
    if(!std::isfinite(gr)||rows<=0)return 0;
    return std::clamp(int(std::lround(std::clamp(gr,0.f,24.f)*rows/24.f)),0,rows);
}
}
