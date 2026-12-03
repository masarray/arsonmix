// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
namespace arsonmix::harmony_v2::layout {
// Exact Figma Titanium V3 static PNG artboard 13:2, reference 13:64.
// Only geometry is shared; no controls or demo values in the PNG.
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
constexpr bool valid(){
    if(dials[0].y!=dials[1].y||dials[0].w!=dials[1].w||dials[0].h!=dials[1].h
        ||dials[0].cx()+dials[1].cx()!=width||lcds[0].cx()+lcds[1].cx()!=width)return false;
    for(std::size_t i=0;i<lcds.size();++i){
        if(dials[i].cx()!=lcds[i].cx()||dials[i].bottom()>=lcds[i].y
            ||lcds[i].x<0||lcds[i].x+lcds[i].w>width||lcds[i].bottom()>height)return false;
        if(i>=2&&(dials[i].y!=dials[2].y||dials[i].w!=dials[2].w||dials[i].h!=dials[2].h||lcds[i].y!=lcds[2].y))return false;
    }
    return wave.x>214&&wave.x+wave.w<826&&wave.bottom()<voices.y;
}
static_assert(valid(),"Harmony V3 ergonomic geometry must remain aligned");
}
