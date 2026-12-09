// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/lms/AfsPrecisionNotch.h"
#include "../src/lms/AfsV3Layout.h"
#include <cassert>
#include <iostream>
#include <limits>
#include <vector>
using namespace armix::lms::afs;
namespace ui=armix::lms::ui::afs;
int main(){
    int cases=0;double worstWidth=0.,worstDepth=0.;
    for(double sr:{44100.,48000.,96000.})for(double f:{80.,125.,250.,500.,1000.,2000.,4000.,8000.,16000.})
    for(double d:{4.,6.,9.,12.,18.,24.})for(double o:{1./80,1./40,1./20}){
        const double bw=octaveBandwidth(f,o);auto n=prepare({f,d,bw},sr);assert(n);
        auto cross=[&](double lo,double hi,bool lower){for(int i=0;i<65;++i){double m=(lo+hi)*.5;bool outside=responseDb(*n,m,sr)>-3.;if(outside==lower)lo=m;else hi=m;}return (lo+hi)*.5;};
        const double actual=cross(f,sr*.5,false)-cross(0.,f,true);
        worstWidth=std::max(worstWidth,std::abs(actual/bw-1.));
        worstDepth=std::max(worstDepth,std::abs(responseDb(*n,f,sr)+d));++cases;
        assert(std::abs(responseDb(*n,0,sr))<1e-7);
        assert(std::abs(responseDb(*n,sr*.5,sr))<1e-7);
    }
    assert(cases==486&&worstWidth<1e-7&&worstDepth<1e-7);
    assert(!prepare({1000,3,10},48000));assert(!prepare({1000,12,10},0));assert(!prepare({1000,12,std::numeric_limits<double>::quiet_NaN()},48000));
    NotchBank bank;bank.reset(48000);NotchBank::Bank target{};
    std::vector<float> l(256),r(256);for(int i=0;i<256;++i){l[i]=float(std::sin(i*.13));r[i]=-l[i];}
    const auto orig=l,origR=r;bank.process(l.data(),r.data(),l.size());assert(l==orig&&r==origR);
    target[0]=*prepare({1000,18,octaveBandwidth(1000,1./80)},48000);bank.request(target);
    double sumL=0.,sumR=0.;std::size_t sample=0;
    for(int b=0;b<500;++b){for(int i=0;i<256;++i,++sample){l[i]=float(.25*std::sin(2.*std::numbers::pi_v<double>*1000.*double(sample)/48000.));r[i]=0.;}bank.process(l.data(),r.data(),l.size());for(int i=0;i<256;++i){assert(std::isfinite(l[i])&&r[i]==0);if(b>=450){sumL+=double(l[i])*l[i];sumR+=1.;}}}
    const double attenuation=20.*std::log10(std::sqrt(sumL/sumR)/(.25/std::sqrt(2.)));assert(std::abs(attenuation+18.)<.04);
    target[0]=*prepare({900,12,8},48000);bank.request(target);bank.process(l.data(),r.data(),16);target[0]={};bank.request(target);for(int b=0;b<5;++b)bank.process(l.data(),r.data(),256);assert(bank.settled());l=orig;r=origR;bank.process(l.data(),r.data(),256);assert(l==orig&&r==origR);
    auto a=ui::layout(1180,580,true);assert(a.wide&&std::abs(a.graph.w-766.6f)<.001f&&a.graph.h==447&&a.controls.y==494&&a.modes[0].x==736);
    auto b=ui::layout(1904,430,false);assert(b.graph.w==1415&&b.graph.h==297&&b.list.x==1431&&b.controls.y==344);
    auto c=ui::layout(760,600,true);assert(c.graph.h==320&&c.list.y==385&&c.list.h==124);
    auto d=ui::layout(700,396,false);assert(d.graph.h==167&&d.list.y==232&&d.list.h==73);
    auto e=ui::layout(528,366,false);assert(e.graph.h==154&&e.list.y==219&&e.list.h==56);
    auto f=ui::layout(528,366,false,true);assert(f.graph.w==0&&f.list.y==59&&f.list.h==216);
    auto g=ui::layout(700,396,false,true);assert(g.list.h==246);
    for(int w=480;w<=2400;w+=16)for(int h=340;h<=900;h+=10){auto x=ui::layout(w,h,false);assert(x.fits&&x.list.w>0&&x.list.h>0&&x.plot.h>0);assert(x.list.y+x.list.h<=x.controls.y);for(const auto& k:x.actions)if(k.w>0)assert(k.x+k.w<=w-8&&k.y+k.h<=x.footer.y);}
    std::cout<<cases<<" mathematical cases; max width error "<<worstWidth<<", max depth error "<<worstDepth<<" dB; PCM "<<attenuation<<" dB; seven reference geometries + resize sweep PASS\n";
}
