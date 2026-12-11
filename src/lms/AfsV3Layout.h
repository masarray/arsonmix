// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <array>

namespace armix::lms::ui::afs {
// Owner-approved Figma V3 (620:15229); local client coordinates, logical pixels.
// Shared draw/hit geometry. No audio state and no global scaling.
struct Box {float x{},y{},w{},h{};constexpr bool operator==(const Box&)const=default;};
struct Layout {
    Box title{},graph{},plot{},list{},rows{},controls{},footer{},close{},selected{};
    std::array<Box,5> modes{};
    std::array<Box,3> rta{};
    std::array<Box,10> actions{};
    bool fits{},wide{},listFocus{},compact{};
};
inline constexpr Layout layout(int w,int h,bool standalone,bool listFocus=false) noexcept {
    Layout g;
    // Smaller embedded viewports should use host focus/expand rather than squash controls.
    if(w<480||h<340)return g;
    g.fits=true;g.wide=w>=1000;g.listFocus=!g.wide&&listFocus;
    const float width=float(w),height=float(h),rail=g.wide?34.f:52.f;
    const float gy=rail+7.f,cy=height-(g.wide?86.f:85.f),body=cy-6.f-gy;
    g.title={1,1,width-2,rail-1};g.controls={8,cy,width-16,g.wide?62.f:61.f};
    g.footer={10,height-20,width-20,19};
    if(standalone)g.close={width-34,3,30,28};
    if(g.wide){
        const float tw=std::clamp(width*.33f,330.f,465.f),gw=width-tw-24.f;
        g.graph={8,gy,gw,body};g.list={16+gw,gy,tw,body};
        const float sx=width-410.f-(standalone?34.f:0.f);
        for(int i=0;i<5;++i)g.modes[i]={sx+i*80.f,4,76,25};
        constexpr std::array<float,9> widths{104,100,132,90,102,82,82,96,82};
        float x=18;for(int i=0;i<9;++i){g.actions[i]={x+(i==1?33.f:0.f),cy+24,widths[i]-(i==1?33.f:0.f),25};x+=widths[i]+8;}
        g.rows={g.list.x+5,gy+39,tw-10,std::max(0.f,body-94)};
        if(standalone&&body>=400)g.selected={g.list.x+10,gy+246,tw-20,129};
    }else{
        const float mw=std::min(87.f,(width-24)/5-4);
        for(int i=0;i<5;++i)g.modes[i]={10+i*(mw+4),27,mw,21};
        const float th=std::min(124.f,std::max(56.f,56.f+(height-366.f)*17.f/30.f));
        g.compact=th<124.f;
        const float gh=body-th-6;
        if(g.listFocus)g.list={8,gy,width-16,body};
        else {g.graph={8,gy,width-16,gh};g.list={8,gy+gh+6,width-16,th};}
        g.rows={12,g.list.y+39,width-24,g.listFocus?std::max(0.f,g.list.h-90):std::max(17.f,g.list.h-40)};
        const float kw=(width-32)/5-3;
        for(int i=0;i<10;++i)g.actions[i]={15+(i%5)*(kw+3),cy+(i<5?5.f:31.f),kw,22};
    }
    if(g.graph.w>0){
        g.plot={g.graph.x+37,g.graph.y+40,g.graph.w-76,g.graph.h-63};
        for(int i=0;i<3;++i)g.rta[i]={g.graph.x+g.graph.w-127.f+i*40.f,g.graph.y+4,37,19};
    }
    return g;
}
} // namespace armix::lms::ui::afs
