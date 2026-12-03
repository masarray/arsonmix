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
    {62,431,56,56},{232,431,56,56},{752,431,56,56},{922,431,56,56},
    {402,466,118,30},{520,466,118,30}}};
inline constexpr std::array<Rect,6> lcds{{
    {47,270,128,42},{865,270,128,42},
    {52,491,76,22},{222,491,76,22},{742,491,76,22},{912,491,76,22}}};
inline constexpr Rect wave{184,108,672,180},notes{272,298,496,36},voices{272,348,496,50};
inline constexpr int waveY=198;
inline constexpr Rect preset{72,14,216,30},compare{299,14,49,30},mode{574,14,126,30},key{759,14,43,30},scale{866,14,151,30},bypass{21,15,32,27};
inline constexpr std::array<Rect,3> voiceButtons{{{496,364,16,16},{620,364,16,16},{744,364,16,16}}};
inline constexpr Rect filterReadouts{402,449,236,85},brand{365,12,190,34},keyCaption{721,14,35,30},scaleCaption{819,14,43,30};
inline constexpr std::array<Rect,6> labels{{{47,317,128,17},{865,317,128,17},{30,516,120,18},{200,516,120,18},{720,516,120,18},{890,516,120,18}}};
inline constexpr Rect headerInterior{20,10,1000,38},bottomInterior{20,429,1000,108};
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
            if(dials[i].cx()!=lcds[i].cx()||dials[i].bottom()>=lcds[i].y||lcds[i].bottom()>=labels[i].y)return false;
        }
    }
    return dials[2].cx()+dials[5].cx()==width&&dials[3].cx()+dials[4].cx()==width
        &&filterReadouts.cx()==width/2&&contains(bottomInterior,filterReadouts)&&validHits()&&wave.bottom()<notes.y&&notes.bottom()<voices.y;
}
static_assert(valid(),"Harmony V12 geometry and foreground hit targets must remain aligned");
}
