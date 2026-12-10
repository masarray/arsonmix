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
    check(delayDisplayRange(0.)==5.&&delayDisplayRange(2.5)==5.&&delayDisplayRange(4.01)==10.&&delayDisplayRange(500.)==500.);
    check(std::abs(2.5*speedOfSoundMetresPerMs-.8575)<1.e-8);
    check(delayDragValue(2.5,40,200,5.)==3.5&&delayDragValue(2.5,40,200,5.,true)==2.6);
    check(delayDragValue(0.,-900,200,5.)==0.&&delayDragValue(490.,900,200,500.)==500.);
    for(int w:{252,300,508,680,988})for(int h:{124,143,167,179})for(double ms:{0.,.01,2.5,5.,20.,100.,500.}){
        const Rect panel{10,20,w,h};const auto a=delayAlignment(panel,ms,delayDisplayRange(ms));
        check(a.fits&&a.travel>0&&a.current>=a.start&&a.current<=a.end);
        check(a.reference.x>=panel.x&&a.reference.x+a.reference.w<=a.delayed.x);
        check(a.delayed.x+a.delayed.w<=panel.x+panel.w);
        check(a.reference.y+a.reference.h<=a.dimensionY&&a.rulerY<panel.y+panel.h);
        if(ms==0.)check(a.current==a.start);
    }
    for(int w:{288,320,544,599,600,716,1024,1920}){
        for(int i=0;i<10;++i){auto a=dlmsChainKey(w,i);check(a.x>=0&&a.x+a.w<=w&&a.h==26);
            for(int j=i+1;j<10;++j){auto b=dlmsChainKey(w,j);check(a.x+a.w<=b.x||b.x+b.w<=a.x||a.y+a.h<=b.y||b.y+b.h<=a.y);}}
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
    for(int w:{1024,1280,1366,1440,1920,2560,3840})for(int h:{704,720,728,736,767,768,800,900,1020,1440})
    for(int n:{0,1,8,32})for(int first:{-20,0,3,31})for(bool focus:{false,true})
    for(int delta:{-5000,0,5000}){
        auto g=layout(w,h,n,first,focus,delta);
        check(g.fits&&g.graph.w>0&&g.graph.h>=150);
        check(g.graph.x+g.graph.w<=w&&g.graph.y+g.graph.h<h-footer);
        check(g.inspectorOverlay==(w<1400));
        if(!g.inspectorOverlay)check(g.inspector.x>=g.graph.x+g.graph.w&&g.inspector.x+g.inspector.w<=w);
        if(focus){check(g.bank.w==0&&g.main.w==0);continue;}
        check(g.main.x==8&&g.main.w==g.stripWidth&&g.bank.x>=g.main.x+g.main.w&&g.stripWidth>=105&&g.stripWidth<=208);
        check(g.bank.h>=384||g.compact);
        check(g.bank.h>=minBank&&g.bank.y+g.bank.h<=h-footer&&g.graph.y+g.graph.h<g.bank.y);
        check(g.bank.x+g.bank.w<=w&&g.firstOutput>=0&&g.firstOutput+g.visibleOutputs<=n);
        auto next=layout(w,h,n,pageBank(g,1));check(next.firstOutput>=g.firstOutput);
        auto prev=layout(w,h,n,pageBank(g,-1));check(prev.firstOutput<=g.firstOutput);
    }
    const auto work=layout(1366,728,8,0);
    check(work.fits&&work.graph.y==148&&work.bank.h>=minBank);
    check(work.bank.y+258<=work.bank.y+work.bank.h-48); // fader readback vs port picker
    const auto embedded=embeddedLayout(1920,944,8,0);
    check(embedded.fits&&embedded.visibleOutputs==8&&embedded.graph.w==1510);
    check(embedded.bank.y+embedded.bank.h<=944-footer);
    for(int w:{760,1008,1024,1366,1920})for(int h:{576,600,628,652,692,944})for(bool focus:{false,true}){
        const auto x=embeddedLayout(w,h,8,0,focus);
        check(x.fits&&x.graph.x+x.graph.w<=w&&x.graph.y+x.graph.h<=h-footer&&x.graph.h>=90);
        if(!focus)check(x.bank.x+x.bank.w<=w&&x.bank.h>=minBank&&x.bank.y+x.bank.h<=h-footer);
    }
    // Approved 50:50 workspace: editor 940x396, channel header below it.
    const auto dock=embeddedLayout(956,936,8,0);
    const int bottom=dock.graph.y-36+396;
    const auto reflow=reserveContextualBank(dock,bottom);
    check(reflow.bank.y-35>=bottom+4&&reflow.bank.h>=minBank);
    check(reflow.bank.y+reflow.bank.h==dock.bank.y+dock.bank.h&&reflow.visibleOutputs==dock.visibleOutputs);
    check(reflow.main.y==reflow.bank.y&&reflow.main.h==reflow.bank.h);
    const auto shallow=embeddedLayout(544,652,8,0);
    const auto overlay=reserveContextualBank(shallow,shallow.graph.y-36+366);
    check(overlay.bank==shallow.bank&&overlay.main==shallow.main);
    const auto small=embeddedLayout(1366,652,8,0);
    check(small.fits&&small.bank.y+small.bank.h<=652-footer);
    for(int w:{1024,1100,1115,1280,1366,1920})for(int h:{576,652,692,944}){
        const auto g=embeddedLayout(w,h,8,0);
        check(g.fits&&g.visibleOutputs==8&&g.firstOutput==0);
        check(g.bank.x+7*g.stripPitch+g.stripWidth<=w-8);
        check(158+meterRows(g.bank.h)*14<=g.bank.h-35);
    }
    // Actual browser dock viewport, including the browser model's minimum mixer width.
    for(int w:{288,320,480,544,599,600,716,759,760,1023})for(int h:{576,600,628,652,692,936})
    for(int first:{-1,0,3,7,32})for(int delta:{-4096,0,4096})for(bool focus:{false,true}){
        const auto g=embeddedLayout(w,h,8,first,focus,delta);
        check(g.fits&&g.graph.w==w-36&&g.graph.h>=90&&g.graph.y+g.graph.h<=h-footer);
        if(!focus){
            check(g.visibleOutputs>=1&&g.firstOutput+g.visibleOutputs<=8);
            check(g.bank.x+g.bank.w<=w-8&&g.bank.w==g.visibleOutputs*g.stripPitch-3);
            check(158+meterRows(g.bank.h)*14<=g.bank.h-35);
            check(g.bank.y+g.bank.h<=h-footer);
            const auto next=embeddedLayout(w,h,8,pageBank(g,1),false,delta);
            check(next.firstOutput>=g.firstOutput);
        }
    }
    const auto dock716=embeddedLayout(716,936,8,0),dock544=embeddedLayout(544,936,8,0);
    check(dock716.visibleOutputs==5&&dock716.bank.y==494&&dock716.bank.h==410);
    check(dock544.visibleOutputs==3&&dock544.bank.y==494&&dock544.bank.h==410);
    check(embedded.bank.y==528&&embedded.bank.h==384);
    for(int h=282;h<=1200;++h){const auto a=stripAnatomy(h);
        check(a.identity<=a.sourceY&&a.sourceY+a.sourceH<=a.rackY);
        check(a.rackY+3*a.rackPitch+a.rackH<=a.keysY&&a.keysY+a.keysH<=a.lcdY);
        check(a.lcdY+a.lcdH<=a.meterY&&a.meterY+meterRows(h)*14<=h-a.portH);
    }
    check(layout(1024,768,8,0,true).graph.h==506);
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
