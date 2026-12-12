// SPDX-License-Identifier: AGPL-3.0-only
#include "../src/lms/DlmsWorkspaceLayout.h"
#include "../src/lms/DlmsCompressorViewModel.h"
#include "../engine/lms/LimiterTelemetry.h"
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace armix::lms::ui;
void check(bool ok){if(!ok){std::cerr<<"DLMS assertion failed\n";std::abort();}}
int main(){
    for(int w:{544,900,1440})for(int h:{704,844,990}){
        const auto legacy=embeddedLayout(w,h,8,0);
        const auto hosted=embeddedLayout(w,h,8,0,false,0,true);
        check(legacy.fits&&hosted.fits);
        check(legacy.graph.y-hosted.graph.y==dlmsHeaderHeight(w));
        check(hosted.graph.y>=32&&hosted.bank.y+hosted.bank.h<=h);
        check(legacy.visibleOutputs==hosted.visibleOutputs);
    }
    check(delayDisplayRange(0.)==5.&&delayDisplayRange(2.5)==5.&&delayDisplayRange(4.01)==10.&&delayDisplayRange(500.)==500.);
    check(std::abs(2.5*speedOfSoundMetresPerMs-.8575)<1.e-8);
    check(delayDragValue(2.5,40,200,5.)==3.5&&delayDragValue(2.5,40,200,5.,true)==2.6);
    check(delayDragValue(0.,-900,200,5.)==0.&&delayDragValue(490.,900,200,500.)==500.);
    for(int w:{252,300,508,680,988})for(int h:{100,124,143,167,179,280,460})for(double ms:{0.,.01,2.5,5.,20.,100.,500.}){
        const Rect panel{10,20,w,h};const auto a=delayAlignment(panel,ms,delayDisplayRange(ms));
        check(a.fits&&a.travel>0&&a.current>=a.start&&a.current<=a.end);
        check(a.reference.x>=panel.x&&a.reference.x+a.reference.w<=a.delayed.x);
        check(a.delayed.x+a.delayed.w<=panel.x+panel.w);
        check(a.reference.y+a.reference.h<=a.dimensionY&&a.rulerY<panel.y+panel.h);
        check(a.reference.y>=panel.y+34&&a.reference.y==a.delayed.y);
        check(a.dimensionY-(a.reference.y+a.reference.h)>=5&&a.dimensionY-(a.reference.y+a.reference.h)<=17);
        if(ms==0.)check(a.current==a.start);
    }
    struct Port{int physical,ordinal;bool occupied;};
    check(uniqueDlmsPort(std::array<Port,2>{{{0,0,true},{1,1,true}}})==-1);
    check(uniqueDlmsPort(std::array<Port,2>{{{0,0,true},{4,1,false}}})==4);
    check(uniqueDlmsPort(std::array<Port,2>{{{2,0,false},{4,1,false}}})==-1);
    check(uniqueDlmsPort(std::array<Port,2>{{{2,0,false},{4,1,false}}},1)==4);
    check(uniqueDlmsPort(std::array<Port,2>{{{2,0,false},{4,1,true}}},1)==2);
    for(int w:{288,320,544,599,600,716,760,1024,1920}){
        for(int i:{0,1,2,3}){auto a=dlmsChainKey(w,i);check(a.x>=0&&a.x+a.w<=w&&a.h==dlmsCommandHeight&&a.y>=0&&a.y+a.h<=dlmsHeaderHeight(w));
            for(int j:{0,1,2,3})if(i!=j){auto b=dlmsChainKey(w,j);check(a.x+a.w<=b.x||b.x+b.w<=a.x||a.y+a.h<=b.y||b.y+b.h<=a.y);}}
        for(int i:{4,5,6,7,8,9})check(dlmsChainKey(w,i)==Rect{});
    }
    for(int w:{87,112,190})for(int h=70;h<=336;++h){const auto f=ariFaderGeometry(w,h);
        check(f.width>0&&f.width<=24&&f.height<=51&&f.height<=h*3/10&&std::abs(f.height*36-f.width*77)<=18);
        check(f.travel>=h-h*3/10-6);
        check(f.travel>0&&f.top+f.bottom+f.travel==h);
        const int center=w*65/100,left=center-f.width/2,right=left+f.width;
        check(left>=35&&right<=w-12);
    }
    check(ariFaderGeometry(190,210).width==23&&ariFaderGeometry(190,210).height==49);
    const auto normal=ariFaderGeometry(190,150);
    check(normal.width==21&&normal.height==45&&normal.travel==99);
    for(int h=70;h<=336;++h){const auto f=ariFaderGeometry(87,h);const int det=(f.height*38+38)/77;
        check(f.top-det==3&&f.top+f.travel-det+f.height==h-3);}

    for(int travel=18;travel<=330;++travel){
        check(ariFaderTick(travel,0)&&ariFaderTick(travel,-60));
        int previous=-100;
        for(int db:{6,0,-12,-24,-36,-48,-60})if(ariFaderTick(travel,db)){
            const int y=((6-db)*travel+33)/66;
            check(y-previous>=12);previous=y;
        }
    }
    check(!layout(1023,768,8,0).fits);
    for(int w:{528,700,940,1008})for(int h:{330,366,396,420}){
        const auto c=compressorLayout(w,h);check(c.fits);
        check(c.graph.x+c.graph.w+8==c.bay.x);
        check(c.graph.h==c.bay.h&&c.led.h>=c.meter.h-56);
        check(c.toggle.x+c.toggle.w+6==c.link.x);
        check(c.link.x+c.link.w<c.close.x);
        for(int i=0;i<6;++i){const auto k=c.knobs[i];check(k.x>=c.bay.x&&k.x+k.w<c.meter.x&&k.y+k.h<=c.bay.y+c.bay.h);}
        check(compressorLedSteps(0.f,c.rows)==0&&compressorLedSteps(24.f,c.rows)==c.rows);
    }
    const auto fifty=compressorLayout(940,396);check(fifty.graph.w==674&&fifty.rows==19);
    check(compressorLayout(528,366).rows==17&&compressorLayout(700,396).rows==19&&compressorLayout(1008,330).rows==14);
    armix::lms::CompressorGrBucket bucket;bucket.prepare(48000.);
    armix::lms::CompressorGrHistory history;
    check(bucket.push(7.f,1200)==0);
    const auto peak=bucket.push(1.f,1200);check(history.observe(peak)&&history.latest().db==7.f);
    check(!history.observe(peak));bucket.push(2.f,2400);
    check(history.observe(bucket.push(4.f,2400))&&!history.at(118).valid&&history.latest().db==4.f);
    const auto lastGr=bucket.push(3.f,2400);check(history.observe(lastGr));
    history.expire();check(!history.latest().valid&&!history.observe(lastGr));
    check(history.observe(bucket.push(2.f,2400))&&history.latest().valid&&history.latest().db==2.f);
    history.reset();check(!history.latest().valid&&history.observe(lastGr));
    armix::lms::LimiterBucket limiter;limiter.prepare(48000.);
    armix::lms::LimiterHistory limitHistory;
    const auto lastLimit=limiter.push(.5f,.25f,.5f,2400);
    check(limitHistory.observe(lastLimit)&&limitHistory.latest().valid);
    limitHistory.expire();check(!limitHistory.latest().valid&&!limitHistory.observe(lastLimit));
    check(limitHistory.observe(limiter.push(.25f,.25f,1.f,2400))&&limitHistory.latest().valid&&limitHistory.latest().gr==0.f);
    limitHistory.reset();check(!limitHistory.latest().valid&&limitHistory.observe(lastLimit));
    bucket.prepare(48000.);check(armix::lms::compressorGrSequence(bucket.push(5.f,7200))==3);
    check(!layout(1024,minHeight-1,8,0).fits);
    for(int w:{288,320,544,716,760,1024,1280,1366,1500,1920,2560,3840})
    for(int h:{576,600,628,652,692,766,944,1020,1440})
    for(int n:{0,1,8,32})for(int first:{-20,0,3,31})for(bool focus:{false,true})
    for(int delta:{-5000,0,5000}){
        const auto g=embeddedLayout(w,h,n,first,focus,delta);
        check(g.fits&&g.graph.w>0&&g.graph.h>=90);
        check(g.graph.x+g.graph.w<=w&&g.graph.y+g.graph.h<h-footer);
        check(g.inspector.x>=g.graph.x+g.graph.w&&g.inspector.x+g.inspector.w<=w);
        if(focus){check(g.bank.w==0&&g.main.w==0);continue;}
        check(g.bank.x==8&&g.stripWidth>=139&&g.stripWidth<=260);
        check(g.bank.h>=282&&g.bank.y+g.bank.h<=h-footer&&g.graph.y+g.graph.h<g.bank.y);
        check(g.bank.x+g.bank.w<=w&&g.firstOutput>=0&&g.firstOutput+g.visibleOutputs<=n);
        check(g.bank.w==(g.visibleOutputs?g.visibleOutputs*g.stripPitch-3:0));
        if(g.main.w){check(w>=768&&g.main.y==g.graph.y&&g.main.h==g.graph.h&&g.main.x+g.main.w<g.graph.x);}
        if(w<768)check(g.main==Rect{});
        const auto a=stripAnatomy(g.bank.h);check(a.meterY+meterRows(g.bank.h)*14<=g.bank.h);
        auto next=embeddedLayout(w,h,n,pageBank(g,1));check(next.firstOutput>=g.firstOutput);
        auto prev=embeddedLayout(w,h,n,pageBank(g,-1));check(prev.firstOutput<=g.firstOutput);
    }
    const auto desktop=embeddedLayout(1920,944,8,0),compact=embeddedLayout(1280,766,8,0);
    check(desktop.main.w>0&&desktop.visibleOutputs==8&&std::abs(desktop.graph.h+36-desktop.bank.h)<=1);
    check(compact.main.w>0&&compact.visibleOutputs==6&&std::abs(compact.graph.h+36-compact.bank.h)<=1);
    for(int w=139;w<=260;++w)for(int h=282;h<=1440;++h){
        const auto a=stripAnatomy(h);const auto s=stripLanes(w,h);
        const auto right=[](Rect r){return r.x+r.w;};const auto bottom=[](Rect r){return r.y+r.h;};
        check(a.identity<=a.sourceY&&a.sourceY+a.sourceH<=a.lcdY&&a.lcdY+a.lcdH<=a.meterY);
        check(a.sourceH==28&&a.lcdY==59&&right(s.gain)<s.clip.x&&right(s.clip)==w-5);
        check(right(s.meter)+4==s.fader.x&&right(s.fader)+4==s.rack.x&&right(s.rack)<=w-5);
        check(s.meter.h==s.fader.h&&s.fader.h==s.rack.h&&s.meter.h==meterRows(h)*14);
        const auto track=stripFaderTrack(s),scale=stripGainScale(s);const auto cap=stripCapGeometry(s);
        check(track.w>=17&&right(track)==scale.x&&right(scale)==right(s.fader));
        check(cap.width<=track.w-8&&cap.height<=51&&cap.travel>0&&cap.top+cap.bottom+cap.travel==track.h);
        check(bottom(s.meter)<=h-6&&h-6-bottom(s.meter)<14);
        for(int k=0;k<5;++k){const auto b=stripRackKey(s,k);check(b.x==s.rack.x&&right(b)==right(s.rack)&&b.h>=30&&b.h==stripRackKey(s,0).h&&bottom(b)<=bottom(s.rack));if(k)check(bottom(stripRackKey(s,k-1))<b.y);}
        check(stripRackKey(s,-1)==Rect{}&&stripRackKey(s,5)==Rect{});
    }
    for(int w:{288,320,544,716,956,1024,1280,1920,2560})for(bool focused:{false,true}){
        const auto g=embeddedLayout(w,944,8,0,focused);
        const bool bankFocus=!focused&&w>=544;
        const auto link=dlmsTitleKey(g,w,bankFocus,1);
        const auto focus=dlmsTitleKey(g,w,bankFocus,2);
        check(link.w>0&&link.x>=0&&link.x+link.w<=w&&link.y+link.h<=g.graph.y);
        if(!bankFocus)check(focus.x>=0&&focus.x+focus.w<=link.x);
        else check(focus==Rect{});
    }
    check(dlmsChainKey(1920,3)==Rect{12,8,102,30});
    const auto dock=embeddedLayout(956,936,8,0);
    check(dlmsChainKey(956,3)==Rect{12,7,102,30});
    check(dock.visibleOutputs==5&&dock.stripWidth==185&&dock.bank.w==937);
    const auto dock50=embeddedLayout(956,998,8,0);
    check(dock50.visibleOutputs==5&&dock50.bank.h>=400&&stripCapGeometry(stripLanes(dock50.stripWidth,dock50.bank.h)).width==23);
    const auto narrow=embeddedLayout(716,936,8,0);
    check(narrow.visibleOutputs==3&&narrow.stripWidth>=200);
    check(pageBank(dock,1)==5&&embeddedLayout(956,936,8,5).firstOutput==3);
    for(int w:{288,544,716,956,1280,1920})for(int h:{576,652,766,936}){
        const auto before=embeddedLayout(w,h,8,0),ctx=contextEditorLayout(before,344);
        check(ctx.bank.h>=184&&ctx.bank.y+ctx.bank.h==before.bank.y+before.bank.h);
        check(ctx.graph.y+ctx.graph.h+11<=ctx.bank.y-35&&ctx.main.w==before.main.w);
        if(ctx.main.w)check(ctx.main.h==ctx.graph.h&&ctx.main.x+ctx.main.w<ctx.graph.x);
        if(w>=544&&h>=652)check(ctx.graph.h+43>=344);
    }
    for(double rate:{8000.,44100.,48000.,96000.,192000.}){
        check(validSplits(defaultSplits,rate));
        for(int k=0;k<=1000;++k){
            double p=k/1000.;check(std::abs(fractionAt(hzAt(p,rate),rate)-p)<1e-10);
            for(std::size_t i=0;i<3;++i){
                auto a=moveSplit(defaultSplits,i,hzAt(p,rate),rate);
                check(validSplits(a,rate));
                for(std::size_t j=0;j<3;++j)if(j!=i)check(a[j]==defaultSplits[j]);
            }
        }
        for(std::size_t i=0;i<3;++i){
            auto up=keyboardSplit(defaultSplits,i,1,false,rate);
            auto fine=keyboardSplit(defaultSplits,i,1,true,rate);
            check(validSplits(up,rate)&&up[i]>fine[i]&&fine[i]>defaultSplits[i]);
            check(moveSplit(defaultSplits,i,std::numeric_limits<double>::quiet_NaN(),rate)==defaultSplits);
        }
    }
    check(!validSplits(defaultSplits,0.));
    check(moveSplit(defaultSplits,3,100.,48000.)==defaultSplits);
    std::cout<<"DLMS responsive layout and crossover intent PASS\n";
}
