// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
#include <initializer_list>
namespace arsonmix::harmony_v2::layout {
// Shared fixed native artboard geometry for V3 through Precision Raster.
// Only static hardware artwork is baked; values and hit targets are native.
struct Rect {int x,y,w,h;constexpr int cx()const{return x+w/2;}constexpr int bottom()const{return y+h;}};
inline constexpr int width=1040,height=580;
inline constexpr std::array<Rect,8> dials{{
    {31,107,160,160},{849,107,160,160},
    {62,483,48,48},{244,483,48,48},{748,483,48,48},{930,483,48,48},
    {416,488,112,30},{528,488,108,30}}};
inline constexpr std::array<Rect,6> lcds{{
    {47,291,128,48},{865,291,128,48},
    {118,503,76,26},{300,503,76,26},{664,503,76,26},{846,503,76,26}}};
inline constexpr Rect wave{235,111,570,210},voices{235,340,570,57};
inline constexpr int waveY=216;
inline constexpr Rect preset{250,17,166,22},compare{426,17,54,22},mode{490,17,145,22},key{686,17,54,22},scale{803,17,145,22},bypass{87,17,24,22};
inline constexpr std::array<Rect,3> voiceButtons{{{493,361,18,18},{635,361,18,18},{777,361,18,18}}};
inline constexpr Rect filterReadouts{410,480,232,52};
inline constexpr Rect brand{120,17,123,24},keyCaption{644,17,38,22},scaleCaption{750,17,49,22};
inline constexpr std::array<Rect,6> labels{{{47,272,128,17},{865,272,128,17},{118,484,76,17},{300,484,76,17},{664,484,76,17},{846,484,76,17}}};
// Conservative visual interior zones derived from the V7 raster, not mere alpha support.
inline constexpr Rect headerInterior{87,16,861,26},bottomInterior{60,480,920,52};
constexpr bool contains(Rect outer,Rect inner){return inner.x>=outer.x&&inner.y>=outer.y&&inner.x+inner.w<=outer.x+outer.w&&inner.bottom()<=outer.bottom();}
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
    return within(wave)&&within(voices)&&within(filterReadouts);
}
constexpr bool valid(){
    if(dials[0].y!=dials[1].y||dials[0].w!=dials[1].w||dials[0].h!=dials[1].h
        ||dials[0].cx()+dials[1].cx()!=width||lcds[0].cx()+lcds[1].cx()!=width)return false;
    for(auto r:{preset,compare,mode,key,scale,bypass,brand,keyCaption,scaleCaption})if(!contains(headerInterior,r))return false;
    for(std::size_t i=0;i<lcds.size();++i){
        if(!within(lcds[i])||!within(labels[i])||intersects(dials[i],labels[i])||intersects(lcds[i],labels[i]))return false;
        if(i<2){
            if(dials[i].cx()!=lcds[i].cx()||labels[i].cx()!=lcds[i].cx()||dials[i].bottom()>=labels[i].y||labels[i].bottom()>lcds[i].y)return false;
        }else{
            if(!contains(bottomInterior,dials[i])||!contains(bottomInterior,lcds[i])||!contains(bottomInterior,labels[i]))return false;
            if(dials[i].y!=dials[2].y||dials[i].w!=dials[2].w||dials[i].h!=dials[2].h||lcds[i].y!=lcds[2].y||labels[i].cx()!=lcds[i].cx())return false;
            if(i<4?dials[i].x+dials[i].w>=lcds[i].x:lcds[i].x+lcds[i].w>=dials[i].x)return false;
        }
    }
    if(!contains(bottomInterior,filterReadouts))return false;
    return validHits()&&wave.x>214&&wave.x+wave.w<826&&wave.bottom()<voices.y;
}
static_assert(valid(),"Harmony V7 frame-safe geometry must remain aligned");
}
