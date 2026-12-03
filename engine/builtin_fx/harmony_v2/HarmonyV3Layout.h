// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
#include <initializer_list>
namespace arsonmix::harmony_v2::layout {
// V11 optical depth: only the two primary dial bounds may intersect the
// rear waveform plane. The alpha-verified foreground occludes that plane.
struct Rect {int x,y,w,h;constexpr int cx()const{return x+w/2;}constexpr int bottom()const{return y+h;}};
inline constexpr int width=1040,height=550;
inline constexpr std::array<Rect,8> dials{{
    {31,100,160,160},{849,100,160,160},
    {49,461,64,64},{231,461,64,64},{745,461,64,64},{927,461,64,64},
    {411,477,109,30},{520,477,109,30}}};
inline constexpr std::array<Rect,6> lcds{{
    {47,270,128,42},{865,270,128,42},
    {121,492,76,26},{303,492,76,26},{661,492,76,26},{843,492,76,26}}};
inline constexpr Rect wave{184,108,672,180},notes{272,298,496,36},voices{272,348,496,50};
inline constexpr int waveY=198;
inline constexpr Rect preset{206,18,174,24},compare{390,18,54,24},mode{454,18,151,24},key{664,18,62,24},scale{796,18,220,24},bypass{24,18,26,24};
inline constexpr std::array<Rect,3> voiceButtons{{{496,364,16,16},{620,364,16,16},{744,364,16,16}}};
inline constexpr Rect filterReadouts{411,466,218,57},brand{62,18,138,24},keyCaption{622,18,38,24},scaleCaption{742,18,48,24};
inline constexpr std::array<Rect,6> labels{{{47,317,128,17},{865,317,128,17},{121,472,76,17},{303,472,76,17},{661,472,76,17},{843,472,76,17}}};
inline constexpr Rect headerInterior{20,14,1000,32},bottomInterior{40,450,960,80};
constexpr bool contains(Rect outer,Rect inner){return inner.x>=outer.x&&inner.y>=outer.y&&inner.x+inner.w<=outer.x+outer.w&&inner.bottom()<=outer.bottom();}
inline constexpr std::array<Rect,17> hitTargets{{dials[0],dials[1],dials[2],dials[3],dials[4],dials[5],dials[6],dials[7],preset,compare,key,scale,bypass,voiceButtons[0],voiceButtons[1],voiceButtons[2],mode}};
constexpr bool within(Rect r){return r.x>=0&&r.y>=0&&r.w>0&&r.h>0&&r.x+r.w<=width&&r.bottom()<=height;}
constexpr bool intersects(Rect a,Rect b){return a.x<b.x+b.w&&b.x<a.x+a.w&&a.y<b.bottom()&&b.y<a.bottom();}
constexpr bool validHits(){
    for(std::size_t i=0;i<hitTargets.size();++i){
        if(!within(hitTargets[i])||(i>=2&&intersects(hitTargets[i],wave))||intersects(hitTargets[i],notes))return false;
        for(std::size_t j=i+1;j<hitTargets.size();++j)if(intersects(hitTargets[i],hitTargets[j]))return false;
        for(auto lcd:lcds)if(intersects(hitTargets[i],lcd))return false;
    }
    for(auto lcd:lcds)if(!within(lcd)||intersects(lcd,wave)||intersects(lcd,notes)||intersects(lcd,voices))return false;
    return within(wave)&&within(notes)&&within(voices)&&within(filterReadouts);
}
constexpr bool valid(){
    if(dials[0].y!=dials[1].y||dials[0].w!=dials[1].w||dials[0].h!=dials[1].h
        ||dials[0].cx()+dials[1].cx()!=width||lcds[0].cx()+lcds[1].cx()!=width)return false;
    for(auto r:{preset,compare,mode,key,scale,bypass,brand,keyCaption,scaleCaption})if(!contains(headerInterior,r))return false;
    for(std::size_t i=0;i<lcds.size();++i){
        if(!within(lcds[i])||!within(labels[i])||intersects(dials[i],labels[i])||intersects(lcds[i],labels[i]))return false;
        if(i<2){
            if(dials[i].cx()!=lcds[i].cx()||labels[i].cx()!=lcds[i].cx()||dials[i].bottom()>=lcds[i].y||lcds[i].bottom()>=labels[i].y)return false;
        }else{
            if(!contains(bottomInterior,dials[i])||!contains(bottomInterior,lcds[i])||!contains(bottomInterior,labels[i]))return false;
            if(dials[i].y!=dials[2].y||dials[i].w!=dials[2].w||dials[i].h!=dials[2].h||lcds[i].y!=lcds[2].y||labels[i].cx()!=lcds[i].cx())return false;
            if(i<4?dials[i].x+dials[i].w>=lcds[i].x:lcds[i].x+lcds[i].w>=dials[i].x)return false;
        }
    }
    return contains(bottomInterior,filterReadouts)&&validHits()&&wave.bottom()<notes.y&&notes.bottom()<voices.y;
}
static_assert(valid(),"Harmony V11 geometry and foreground hit targets must remain aligned");
}
