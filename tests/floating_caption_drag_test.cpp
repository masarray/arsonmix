// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/FloatingCaptionDrag.h"
#include "../src/NativePopupPlacement.h"
#include <cstdlib>
#include <iostream>

int main() {
    using Drag=armix::ui::FloatingCaptionDrag;
    using Point=Drag::Point;
    const auto check=[](bool ok,const char* reason){
        if(!ok){std::cerr<<reason<<'\n';std::exit(1);}
    };
    for(int grabX:{12,350,648,702}){
        Drag d;
        const Point start{-840,-20};
        const Point mouse{start.x+grabX,start.y+26};
        check(!d.move(mouse),"no movement on a hover");
        d.begin(mouse,start);
        check(!d.move(mouse),"click/synthesized drag has no position change");
        check(!d.move({mouse.x+2,mouse.y-2}),"minor click jitter does not move peer");
        check(d.move({mouse.x+8,mouse.y+5})==Point{-832,-15},"all caption grabs have the same screen delta");
        check(!d.move({mouse.x+8,mouse.y+5}),"repeated pointer avoids compositor invalidation");
        check(d.move({mouse.x+22,mouse.y-6})==Point{-818,-26},"movement does not compound after earlier bounds changes");
        check(d.move(mouse)==start,"can drag precisely back to origin");
        d.end();
        check(!d.move({mouse.x+99,mouse.y}),"release cancels position changes");
    }
    using armix::ui::popup::Box;
    using armix::ui::popup::Size;
    using armix::ui::popup::firstPlacement;
    using armix::ui::popup::grabAt;
    using armix::ui::popup::underCursor;
    const auto inside=[](Box p,Box m){
        return p.x>=m.x&&p.y>=m.y&&p.x+p.w<=m.x+m.w&&p.y+p.h<=m.y+m.h;
    };
    const Box primary{0,0,1920,1040};
    const Box left{-1920,-220,1920,1010};
    const Box above{96,-1150,1680,1110};
    const Box narrow{1920,130,280,82};
    const auto initial=firstPlacement(primary,{334,84});
    check(primary.w-initial.x-initial.w==128&&primary.h-initial.y-initial.h==20,
          "new default is bottom-right with tray/flyout clearance");
    const auto grip=grabAt(initial,{initial.x+83,initial.y+21});
    const auto same=underCursor(primary,{334,84},grip,{initial.x+83,initial.y+21});
    check(same.x==initial.x&&same.y==initial.y,"assistant grab starts with zero displacement");
    const auto normal=underCursor(primary,{334,84},grip,{700,330});
    const auto scaled=underCursor(left,{501,126},grip,{-700,330});
    check(normal.x==617&&normal.y==309&&scaled.x==-825&&scaled.y==298,
          "left-monitor 150% grab preserves the same relative point");
    for(const auto work:{primary,left,above,narrow}){
        for(const auto width:{334,501,668}){
            for(const auto height:{84,114,171,228}){
                const auto a=firstPlacement(work,{width,height});
                const auto bottom=underCursor(work,{width,height},grip,{work.x+work.w-1,work.y+work.h-1});
                const auto top=underCursor(work,{width,height},grip,{work.x,work.y});
                check(inside(a,work)&&inside(bottom,work)&&inside(top,work),
                      "entire assistant fits the selected work area at every edge and size");
            }
        }
    }
    const auto leftAtSeam=underCursor(left,{501,126},grip,{-1,100});
    const auto rightAtSeam=underCursor(primary,{334,84},grip,{0,100});
    check(leftAtSeam.x+leftAtSeam.w==0&&rightAtSeam.x==0,
          "pointer chooses the neighboring monitor at the seam, never the unoccupied gap");
    std::cout<<"Native floating caption and Assistant: fixed grip, mixed-DPI monitors, taskbar and edge containment\n";
}
