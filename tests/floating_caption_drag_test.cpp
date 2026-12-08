// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/FloatingCaptionDrag.h"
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
    std::cout<<"Native floating caption drag: no click jump, frozen screen offset and stable repeat\n";
}
