// SPDX-License-Identifier: AGPL-3.0-only
#include "../../engine/builtin_fx/enhancer/Core.h"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <cstring>
using namespace armix::builtin_fx::enhancer;
static void check(bool ok,const char* msg){if(!ok){std::fprintf(stderr,"FAIL %s\n",msg);std::exit(1);}}
int main(){
    constexpr std::size_t n=4096;
    std::array<float,n> l{},r{},a{},b{};
    for(std::size_t i=0;i<n;++i){l[i]=.4f*std::sin(float(i)*.013f)+.15f*std::sin(float(i)*.31f);r[i]=.3f*std::sin(float(i)*.017f);}
    l[0]=1.5f;r[0]=-1.5f;
    for(double fs:{44100.,48000.,96000.,192000.}){
        Core c,d;check(c.prepare(fs,2,Parameters::neutral()),"neutral prepare");
        a=l;b=r;check(c.process(a.data(),b.data(),n),"neutral process");
        check(std::memcmp(a.data(),l.data(),sizeof(a))==0&&std::memcmp(b.data(),r.data(),sizeof(b))==0,"bit exact neutral including overs");
        check(c.prepare(fs,2)&&d.prepare(fs,2),"default prepare");check(Core::latencySamples()==0,"latency contract");
        a=l;b=r;check(c.process(a.data(),b.data(),n),"whole block");check(a[0]!=0,"impulse onset");
        auto x=l,y=r;for(std::size_t i=0;i<n;i+=127){check(d.process(x.data()+i,y.data()+i,std::min<std::size_t>(127,n-i)),"partition");}
        check(a==x&&b==y,"partition exact");
        double energy=0;for(std::size_t i=0;i<n;++i){check(std::isfinite(a[i])&&std::isfinite(b[i]),"finite");energy+=(a[i]-l[i])*(a[i]-l[i]);}
        check(energy>1e-4,"nontrivial default");
        c.reset();a=l;b=r;check(c.process(a.data(),b.data(),n)&&a==x&&b==y,"reset deterministic");
        Parameters invalid;invalid.amount=std::numeric_limits<float>::quiet_NaN();check(!c.setTargets(invalid)&&c.targets().valid(),"atomic reject");
        check(!c.prepare(0,2),"invalid rate");
        Parameters hot;hot.trimDb=5;check(c.setTargets(hot),"trim ramp");
        a=l;b=r;check(c.process(a.data(),b.data(),n),"trim apply");
        check(c.setTargets(Parameters::neutral()),"neutral ramp");
        for(int k=0;k<2;++k){a=l;b=r;check(c.process(a.data(),b.data(),n),"ramp settle");}
        a=l;b=r;check(c.process(a.data(),b.data(),n)&&a==l&&b==r,"exact dry after automation");
        a.fill(0);b.fill(0);a[0]=std::numeric_limits<float>::infinity();b[3]=std::numeric_limits<float>::quiet_NaN();
        check(c.process(a.data(),b.data(),n),"fault process");for(std::size_t i=0;i<n;++i)check(std::isfinite(a[i])&&std::isfinite(b[i]),"fault finite");
        check(c.prepare(fs,1)&&d.prepare(fs,2),"mono prepare");a=l;b=l;x=l;
        check(c.process(x.data(),nullptr,n)&&d.process(a.data(),b.data(),n),"mono process");check(a==b,"dual mono channels identical");
        float monoError=0;for(std::size_t i=0;i<n;++i)monoError=std::max(monoError,std::abs(a[i]-x[i]));
        std::printf("rate %.0f mono/stereo max error %.9g\n",fs,double(monoError));
        check(monoError<=1e-6f,"mono layout equivalence (floating-point rounding)");
        Parameters w=Parameters::neutral();w.amount=1;w.width=1;check(c.prepare(fs,2,w),"width prepare");
        a=l;b=r;check(c.process(a.data(),b.data(),n),"width process");
        for(std::size_t i=0;i<n;++i)check(std::abs((a[i]+b[i])-(l[i]+r[i]))<1e-6f,"width fold");
    }
    std::puts("PASS enhancer foundation: four rates, neutral, partition, reset, finite, mono, width fold");
}
