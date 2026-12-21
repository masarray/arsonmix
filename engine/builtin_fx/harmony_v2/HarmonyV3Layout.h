// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <cstddef>
#include <initializer_list>
namespace arsonmix::harmony_v2::layout {
struct Rect {int x,y,w,h;constexpr int cx()const{return x+w/2;}constexpr int bottom()const{return y+h;}};
inline constexpr int width=840,height=412;
inline constexpr Rect headerInterior{12,8,816,38},content{12,54,816,218},bottomInterior{12,280,816,120};
inline constexpr Rect piano{140,64,560,140},voices{140,216,560,44};
inline constexpr Rect filterReadouts{278,299,284,79},hpValue{292,307,116,20},lpValue{432,307,116,20};
inline constexpr int voiceSpacing=142,voiceWidth=134;
inline constexpr std::array<Rect,8> dials{{
    {26,79,96,96},{718,79,96,96},
    {58,296,52,52},{178,296,52,52},{610,296,52,52},{730,296,52,52},
    {294,328,126,30},{420,328,126,30}}};
inline constexpr std::array<Rect,6> lcds{{
    {29,180,90,28},{721,180,90,28},
    {47,353,74,22},{167,353,74,22},{599,353,74,22},{719,353,74,22}}};
inline constexpr std::array<Rect,6> labels{{
    {16,211,116,16},{708,211,116,16},{26,378,116,16},
    {146,378,116,16},{578,378,116,16},{698,378,116,16}}};
inline constexpr int captionHeight=48;
inline constexpr Rect preset{22,12,145,30},compare{175,12,44,30},brand{232,12,145,30},
    mode{390,12,105,30},keyCaption{506,12,26,30},key{536,12,45,30},scaleCaption{588,12,38,30},
    scale{630,12,126,30},bypass{766,15,24,24},close{796,15,24,24};
inline constexpr std::array<Rect,3> voiceButtons{{{388,226,20,20},{530,226,20,20},{672,226,20,20}}};
constexpr bool contains(Rect a,Rect b){return b.x>=a.x&&b.y>=a.y&&b.x+b.w<=a.x+a.w&&b.bottom()<=a.bottom();}
constexpr bool within(Rect r){return r.w>0&&r.h>0&&contains({0,0,width,height},r);}
constexpr bool intersects(Rect a,Rect b){return a.x<b.x+b.w&&b.x<a.x+a.w&&a.y<b.bottom()&&b.y<a.bottom();}
inline constexpr std::array<Rect,18> hitTargets{{dials[0],dials[1],dials[2],dials[3],dials[4],dials[5],dials[6],dials[7],
    preset,compare,key,scale,bypass,voiceButtons[0],voiceButtons[1],voiceButtons[2],mode,close}};
constexpr bool valid(){
    if(bypass.y!=close.y||bypass.w!=close.w||close.x-bypass.x-bypass.w!=6)return false;
    for(auto r:{preset,compare,mode,key,scale,bypass,brand,keyCaption,scaleCaption,close})if(!contains(headerInterior,r))return false;
    for(auto r:voiceButtons)if(!contains(voices,r))return false;
    if(!contains(filterReadouts,hpValue)||!contains(filterReadouts,lpValue)||intersects(hpValue,dials[6])||intersects(lpValue,dials[7]))return false;
    if(!contains(content,piano)||!contains(content,voices)||piano.bottom()>=voices.y
        ||!contains(bottomInterior,filterReadouts)||filterReadouts.cx()!=width/2)return false;
    for(std::size_t i=0;i<hitTargets.size();++i){
        const auto h=hitTargets[i];
        if(!within(h)||intersects(h,piano))return false;
        for(std::size_t j=i+1;j<hitTargets.size();++j)if(intersects(h,hitTargets[j]))return false;
        for(auto l:lcds)if(intersects(h,l))return false;
    }
    for(std::size_t i=0;i<lcds.size();++i){
        const auto box=i<2?content:bottomInterior;
        if(!contains(box,lcds[i])||!contains(box,labels[i])||!contains(box,dials[i])
            ||dials[i].cx()!=lcds[i].cx()||lcds[i].cx()!=labels[i].cx()
            ||dials[i].bottom()>=lcds[i].y||lcds[i].bottom()>=labels[i].y
            ||intersects(lcds[i],piano)||intersects(lcds[i],voices)
            ||intersects(labels[i],voices))return false;
    }
    return dials[0].cx()+dials[1].cx()==width&&dials[2].cx()+dials[5].cx()==width&&dials[3].cx()+dials[4].cx()==width;
}
static_assert(valid(),"Harmony compact spacing and hit targets must remain aligned");
}
