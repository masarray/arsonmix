// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
namespace arsonmix::harmony_v2::layout {
// Shared fixed native artboard geometry for V3 through Precision Raster.
// Only static hardware artwork is baked; values and hit targets are native.
struct Rect {int x,y,w,h;constexpr int cx()const{return x+w/2;}constexpr int bottom()const{return y+h;}};
inline constexpr int width=1040,height=612;
inline constexpr std::array<Rect,8> dials{{
    {25,107,172,172},{843,107,172,172},
    {71,436,68,68},{260,436,68,68},{718,436,68,68},{897,436,68,68},
    {416,467,112,30},{528,467,108,30}}};
inline constexpr std::array<Rect,6> lcds{{
    {47,291,128,48},{865,291,128,48},
    {62,507,86,31},{251,507,86,31},{709,507,86,31},{888,507,86,31}}};
inline constexpr Rect wave{235,111,570,210},voices{235,340,570,57};
inline constexpr int waveY=216;
inline constexpr Rect preset{224,15,185,25},compare{424,15,66,25},mode{500,15,162,25},key{716,15,55,25},scale{847,15,165,25},bypass{20,582,78,19};
inline constexpr std::array<Rect,3> voiceButtons{{{493,361,18,18},{635,361,18,18},{777,361,18,18}}};
inline constexpr Rect filterReadouts{410,463,232,82},outputMeter{764,579,271,23};
inline constexpr std::array<Rect,17> hitTargets{{dials[0],dials[1],dials[2],dials[3],dials[4],dials[5],dials[6],dials[7],preset,compare,key,scale,bypass,voiceButtons[0],voiceButtons[1],voiceButtons[2],mode}};
constexpr bool within(Rect r){return r.x>=0&&r.y>=0&&r.w>0&&r.h>0&&r.x+r.w<=width&&r.bottom()<=height;}
constexpr bool intersects(Rect a,Rect b){return a.x<b.x+b.w&&b.x<a.x+a.w&&a.y<b.bottom()&&b.y<a.bottom();}
constexpr bool validHits(){
    for(std::size_t i=0;i<hitTargets.size();++i){
        if(!within(hitTargets[i])||intersects(hitTargets[i],wave))return false;
        for(std::size_t j=i+1;j<hitTargets.size();++j)if(intersects(hitTargets[i],hitTargets[j]))return false;
        for(auto lcd:lcds)if(intersects(hitTargets[i],lcd))return false;
    }
    for(auto lcd:lcds)if(!within(lcd)||intersects(lcd,wave)||intersects(lcd,voices))return false;
    return within(wave)&&within(voices)&&within(filterReadouts)&&within(outputMeter);
}
constexpr bool valid(){
    if(dials[0].y!=dials[1].y||dials[0].w!=dials[1].w||dials[0].h!=dials[1].h
        ||dials[0].cx()+dials[1].cx()!=width||lcds[0].cx()+lcds[1].cx()!=width)return false;
    for(std::size_t i=0;i<lcds.size();++i){
        if(dials[i].cx()!=lcds[i].cx()||dials[i].bottom()>=lcds[i].y
            ||lcds[i].x<0||lcds[i].x+lcds[i].w>width||lcds[i].bottom()>height)return false;
        if(i>=2&&(dials[i].y!=dials[2].y||dials[i].w!=dials[2].w||dials[i].h!=dials[2].h||lcds[i].y!=lcds[2].y))return false;
    }
    return validHits()&&wave.x>214&&wave.x+wave.w<826&&wave.bottom()<voices.y;
}
static_assert(valid(),"Harmony V3 ergonomic geometry must remain aligned");
}
