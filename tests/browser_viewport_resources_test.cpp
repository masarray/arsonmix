// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/browser/BrowserViewportPixels.h"
#include "../engine/browser/BrowserCommitBudget.h"
#include "../tools/browser-source-probe/browser_probe_progress_gap.h"
#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

using namespace armix::browser;
namespace {
struct Rect{int x,y,width,height;};
void require(bool good,const char* label){
    if(!good){std::cerr<<"FAIL "<<label<<'\n';std::exit(1);}
}
void paint(std::vector<std::uint32_t>& pixels,int w,Rect r,std::uint32_t color){
    for(int y=r.y;y<r.y+r.height;++y)
        for(int x=r.x;x<r.x+r.width;++x)pixels[std::size_t(y)*w+x]=color;
}
}
int main(){
    constexpr int w=640,h=480;
    constexpr auto fullBytes=std::size_t(w)*h*4;
    std::vector<std::uint32_t> source(std::size_t(w)*h,0x223344),shared(source.size(),0);
    BrowserViewportPixels cache;
    const std::array<Rect,1> a{{{10,10,40,20}}},b{{{45,25,50,30}}};
    require(cache.accept(source.data(),w,h,a,false)==fullBytes,"first paint full");
    require(cache.publish(shared.data(),false)==fullBytes&&shared==source,"first publication");
    paint(source,w,a[0],0x55aabb);
    require(cache.accept(source.data(),w,h,a,false)==40u*20*4,"only changed pixels accepted");
    // Deliberately skip publish (mailbox busy), then another disjoint update.
    paint(source,w,b[0],0xcc9944);
    require(cache.accept(source.data(),w,h,b,false)==50u*30*4,"second paint bounded");
    require(cache.publish(shared.data(),false)==85u*45*4&&shared==source,"skipped publish retains union");
    require(cache.publish(shared.data(),false)==0&&shared==source,"metadata-only publish");
    // Overlay modifies shared image but not base cache. Recompose on hide.
    shared[7]=0xffffff;cache.invalidatePublication();
    require(cache.publish(shared.data(),false)==fullBytes&&shared==source,"popup restoration");
    shared[7]=0xffffff;
    require(cache.publish(shared.data(),true)==fullBytes&&shared==source,"overlay full base");
    std::fill(source.begin(),source.end(),0x334455);
    require(cache.accept(source.data(),w,h,a,true)==fullBytes,"new document complete");
    require(cache.publish(shared.data(),false)==fullBytes&&shared==source,"new document pixels");
    const std::array<Rect,1> clipped{{{-10,-20,30,40}}};
    auto box=browserPaintDamage(clipped,w,h);
    require(box.left==0&&box.top==0&&box.right==20&&box.bottom==20,"clip negative rectangle");
    const std::array<Rect,1> malformed{{{std::numeric_limits<int>::max(),0,100,10}}};
    box=browserPaintDamage(malformed,w,h);
    require(box.right==w&&box.bottom==h,"malformed rectangle full fallback");
    const std::array<Rect,65> tooMany{};
    require(browserPaintDamage(tooMany,w,h).right==w,"bounded complex damage fallback");
    // Equal area but different stride requires complete image, too.
    require(cache.accept(source.data(),h,w,a,false)==fullBytes,"same area resize");
    require(cache.publish(shared.data(),false)==fullBytes&&shared==source,"resized publication");
    constexpr auto GiB=1024*browserMiB;
    require(browserCommitBudget(false,0,0,0)==1536*browserMiB,"unknown memory fallback");
    require(browserCommitBudget(true,4*GiB,2*GiB,5*GiB)==GiB,"4 GiB unchanged");
    require(browserCommitBudget(true,8*GiB,6*GiB,8*GiB)==2*GiB,"8 GiB unchanged");
    require(browserCommitBudget(true,16*GiB,10*GiB,12*GiB)==4*GiB,"16 GiB headroom");
    require(browserCommitBudget(true,40*GiB,24*GiB,30*GiB)==6*GiB,"40 GiB bounded ceiling");
    require(browserCommitBudget(true,40*GiB,24*GiB,3*GiB)==3*GiB,"commit pressure no lift");
    require(browserCommitBudget(true,40*GiB,4*GiB,30*GiB)==3*GiB,"physical pressure no lift");
    // Older five-second throughput checks could pass despite a 1.2s stall.
    // The negative trace must reject a missing progress interval even if
    // later catch-up would make the aggregate transferred frame count large.
    probe::ProgressGap continuous(probe::pcmGapLimitMs);
    require(continuous.active(true,0),"start PCM monitor");
    for(std::uint64_t ms=100;ms<=5000;ms+=100)
        require(continuous.sample(ms,true),"continuous progress admitted");
    require(continuous.maximumMs()==100,"actual maximum observed");
    probe::ProgressGap interrupted(probe::pcmGapLimitMs);
    require(interrupted.active(true,0)&&interrupted.sample(100,true),"start negative trace");
    require(interrupted.sample(999,false),"short progress gap within test limit");
    require(!interrupted.sample(1100,false),"one second outage rejected");
    require(!interrupted.sample(1300,true),"catch-up cannot erase failed gap");
    probe::ProgressGap viewport(probe::visibleFrameGapLimitMs);
    require(viewport.active(true,0)&&viewport.sample(100,true),"visible painting");
    require(viewport.active(false,200)&&viewport.sample(10000,false),"hidden repaint exempt");
    require(viewport.active(true,10000)&&viewport.sample(10100,true),"visible rearm without hidden gap");
    require(!viewport.sample(11600,false),"visible presentation stall rejected");
    std::cout<<"BROWSER_VIEWPORT_DAMAGE_AND_COMMIT_BUDGET_PASS\n";
    std::cout<<"BROWSER_PROGRESS_GAP_NEGATIVE_TRACE_PASS\n";
}
