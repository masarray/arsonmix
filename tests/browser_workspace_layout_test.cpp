// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/browser/BrowserWorkspaceLayout.h"
#include <cassert>
using namespace armix::browser;
int main(){
    static_assert(browserToolbarHeight==44&&browserToolbarControlHeight==36);
    for(int w=480;w<=3840;++w){
        const auto bar=browserToolbarGeometry(w);
        assert(bar.expanded==(w>=620));
        int right=0;
        const auto fit=[&](Bounds b){
            assert(b.x>=right&&b.y==4&&b.h==browserToolbarControlHeight&&b.w>0);
            assert(b.x+b.w<=w-6);right=b.x+b.w;
        };
        for(auto b:bar.navigation)fit(b);
        fit(bar.address);assert(bar.address.w>=100);
        fit(bar.more);
        if(bar.expanded){fit(bar.dockLeft);fit(bar.dockRight);fit(bar.floating);}
        else assert(bar.dockLeft.w==0&&bar.dockRight.w==0&&bar.floating.w==0);
        assert(right==w-6);
    }
    BrowserWorkspaceLayout s;
    assert((s.geometry(1920,936).mixer==Bounds{0,0,1920,936}));
    s.toggle();
    const auto left=s.geometry(1920,936);
    assert((left.browser==Bounds{0,0,1196,936}));
    assert((left.mixer==Bounds{1204,0,716,936}));
    s.dock(DockSide::right);
    const auto right=s.geometry(1920,936);
    assert((right.browser==Bounds{724,0,1196,936}));
    assert((right.mixer==Bounds{0,0,716,936}));
    assert(s.ratioForDivider(1920,544)==7155);
    s.restoreRatio(s.ratioForDivider(1920,544));
    assert(s.geometry(1920,936).browser.w==1368);
    s.dock(DockSide::left);
    assert(s.geometry(1920,936).browser.w==1368);
    s.restoreRatio(s.ratioForDivider(1920,852));
    assert(s.geometry(1920,936).mixer.w==1060);
    const auto saved=s.browserRatio;
    s.undock();assert(s.geometry(1920,936).floating);
    s.hide();assert(!s.geometry(1920,936).floating);
    s.toggle();assert(s.geometry(1920,936).floating);
    s.dockBack();assert(s.side==DockSide::left&&s.browserRatio==saved);
    assert(s.geometry(700,936).floating&&s.browserRatio==saved);
    assert(!s.geometry(1920,936).floating);
    s.restoreRatio(-1);assert(s.browserRatio==s.defaultRatio);
    for(auto side:{DockSide::left,DockSide::right}){
        s.dock(side);
        for(int w=776;w<=3840;++w){
            for(int x:{-20,0,w/2,w,w+20}){
                s.restoreRatio(s.ratioForDivider(w,x));
                const auto g=s.geometry(w,600);
                assert(!g.floating&&g.browser.w>=480&&g.mixer.w>=288);
                assert(g.browser.w+g.mixer.w+g.splitter.w==w);
                assert(g.browser.h==600&&g.mixer.h==600);
                if(side==DockSide::left)assert(g.browser.x==0&&g.splitter.x==g.browser.w&&g.mixer.x==g.splitter.x+8);
                else assert(g.mixer.x==0&&g.splitter.x==g.mixer.w&&g.browser.x==g.splitter.x+8);
            }
        }
    }
}
