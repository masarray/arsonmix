// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cstdint>

namespace armix::editor {
enum class Placement{hidden,full,dockLeft,dockRight,floating};
struct Rect{int x{},y{},w{},h{};constexpr bool operator==(const Rect&)const=default;};
struct Geometry{Placement effective{Placement::hidden};Rect mixer{},editor{},splitter{};bool displacesBrowser{};};
struct WorkspacePlacement{
    static constexpr int divider=8,minEditorWidth=560,minEditorHeight=420,scale=10000;
    Placement desired{Placement::hidden},last{Placement::full},lastDock{Placement::dockRight};
    int ratio{6250};
    constexpr void select(Placement p)noexcept{
        desired=p;if(p!=Placement::hidden)last=p;
        if(p==Placement::dockLeft||p==Placement::dockRight)lastDock=p;
    }
    constexpr void open()noexcept{select(last);}
    constexpr void hide()noexcept{desired=Placement::hidden;}
    constexpr Geometry geometry(int width,int height,int titleBottom,int ribbonBottom,int minMixer)const noexcept{
        width=std::max(0,width);height=std::max(0,height);titleBottom=std::clamp(titleBottom,0,height);
        ribbonBottom=std::clamp(ribbonBottom,titleBottom,height);minMixer=std::max(1,minMixer);
        Geometry g;g.effective=desired;g.mixer={0,titleBottom,width,height-titleBottom};
        if(desired==Placement::hidden||desired==Placement::floating)return g;
        const int body=height-ribbonBottom;
        if(desired==Placement::full||width<std::int64_t(minEditorWidth)+divider+minMixer||body<minEditorHeight){
            g.effective=Placement::full;g.editor={0,ribbonBottom,width,body};g.mixer={};g.displacesBrowser=true;return g;
        }
        const int available=width-divider;
        const int requested=static_cast<int>((std::int64_t(available)*std::clamp(ratio,0,scale)+scale/2)/scale);
        const int ew=std::clamp(requested,minEditorWidth,available-minMixer),mw=available-ew;
        if(desired==Placement::dockLeft){
            g.editor={0,ribbonBottom,ew,body};g.splitter={ew,ribbonBottom,divider,body};g.mixer={ew+divider,ribbonBottom,mw,body};
        }else{
            g.mixer={0,ribbonBottom,mw,body};g.splitter={mw,ribbonBottom,divider,body};g.editor={mw+divider,ribbonBottom,ew,body};
        }
        g.displacesBrowser=true;return g;
    }
    constexpr void drag(int width,int leadingX,int minMixer)noexcept{
        if(std::int64_t(width)<std::int64_t(minEditorWidth)+divider+std::max(1,minMixer))return;
        if(desired!=Placement::dockLeft&&desired!=Placement::dockRight)return;
        const int available=width-divider,x=std::clamp(leadingX,0,available);
        const int ew=std::clamp(desired==Placement::dockLeft?x:available-x,minEditorWidth,available-std::max(1,minMixer));
        ratio=static_cast<int>((std::int64_t(ew)*scale+available/2)/available);
    }
};
} // namespace armix::editor
