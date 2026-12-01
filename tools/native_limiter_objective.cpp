// SPDX-License-Identifier: AGPL-3.0-only
// Offline objective qualification of actual native LimiterCore; no DSP copy.
#include "LimiterCore.h"
#include <array>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <set>
#include <string>
#include <vector>
#include <cstdlib>
using namespace armix::builtin_fx::limiter;
constexpr unsigned rate=48000,N=rate;
constexpr double pi=std::numbers::pi;
static double db(double v){return v>0?20*std::log10(v):-300;}
static double rms(const std::vector<float>& x,unsigned first,unsigned count){double s=0;for(unsigned i=first;i<first+count;++i)s+=double(x[i])*x[i];return std::sqrt(s/count);}
// Coherent, one-second measurement after one second of settling.
static double amplitude(const std::vector<float>& x,int hz){double a=0,b=0;for(unsigned i=0;i<N;++i){const double p=2*pi*hz*i/rate; a+=x[N+i]*std::cos(p);b+=x[N+i]*std::sin(p);}return 2*std::hypot(a,b)/N;}
static int fold(int hz){hz%=rate;return hz>int(rate/2)?rate-hz:hz;}
static void check(bool ok){if(!ok)std::abort();}
int main(){
    std::cout<<std::setprecision(9)<<"case,frequency1,frequency2,style,actual_gr_db,residual_pct,selected_products_dbc,crest_in_db,crest_out_db\n";
    for(int type=0;type<3;++type){
        const std::vector<int> frequencies=type==0?std::vector<int>{20,30,50,100,997}:type==1?std::vector<int>{60,19000}:std::vector<int>{3001,6007,10007,14009,19001};
        for(int f:frequencies)for(double gr:{1.,3.,6.,10.})for(int style=0;style<4;++style){
            const int f2=type==1?(f==60?7000:20000):0;
            std::vector<float> l(2*N),r(2*N);
            double peak=0;
            for(unsigned i=0;i<l.size();++i){double x=std::sin(2*pi*f*i/rate);if(f2)x+=(f==60?.25:1)*std::sin(2*pi*f2*i/rate);l[i]=float(x);peak=std::max(peak,std::abs(double(l[i])));}
            Settings s;s.autoRelease=style!=0;s.style=static_cast<Style>(style==0?0:style-1);s.ceilingDb=-1;
            auto p=Prepared::make(s,rate);check(bool(p));const double scale=p->ceiling()*std::pow(10.,gr/20)/peak;
            for(auto& v:l)v=float(v*scale);
            r=l;
            double inPeak=0;for(auto v:l)inPeak=std::max(inPeak,std::abs(double(v)));
            const double crestIn=db(inPeak/rms(l,N,N));Core core;check(core.prepare(*p));Summary all;
            for(unsigned i=0;i<l.size();i+=128){const auto n=std::min<unsigned>(128,l.size()-i);const auto m=core.process(l.data()+i,r.data()+i,n);all.minimumGain=std::min(all.minimumGain,m.minimumGain);all.outputPeak=std::max(all.outputPeak,m.outputPeak);}
            check(l==r&&all.outputPeak<=p->ceiling()&&std::abs(-db(all.minimumGain)-gr)<.0001);
            double fundamental=std::pow(amplitude(l,f),2)/2;if(f2)fundamental+=std::pow(amplitude(l,f2),2)/2;
            const double power=std::pow(rms(l,N,N),2);const double residual=std::sqrt(std::max(0.,power-fundamental)/fundamental)*100;
            std::set<int> bins;
            if(type==1){if(f==60)for(int k=1;k<=4;++k){bins.insert(f2-k*f);bins.insert(f2+k*f);}else{bins.insert(f2-f);bins.insert(2*f-f2);bins.insert(2*f2-f);}}
            else if(type==2){for(int k=2;k<=15;++k)if(k*f>int(rate/2)){const int v=fold(k*f);if(v!=f&&v!=0&&v!=int(rate/2))bins.insert(v);}}
            double products=0;for(int hz:bins)products+=std::pow(amplitude(l,hz),2)/2;
            const double crestOut=db(all.outputPeak/rms(l,N,N));
            std::cout<<(type==0?"thdn":type==1?"imd":"stepped_hf_folded_harmonics")<<','<<f<<','<<f2<<','<<(style==0?"fixed180":style==1?"natural":style==2?"punch":"smooth")<<','<<-db(all.minimumGain)<<','<<residual<<','<<(bins.empty()?-300:db(std::sqrt(products/fundamental)))<<','<<crestIn<<','<<crestOut<<'\n';
        }
    }
    // Transient envelope: same sample impulse followed by low-level constant gain probe.
    for(int style=0;style<4;++style){
        Settings s;s.autoRelease=style!=0;s.style=static_cast<Style>(style==0?0:style-1);auto p=Prepared::make(s,rate);Core core;check(core.prepare(*p));
        float l=2,r=-1;auto m=core.process(&l,&r,1);check(l>0&&l<=p->ceiling()&&r==-.5f*l);
        std::vector<float> x(N,.2f),y=x;core.process(x.data(),y.data(),N);
        const double initial=m.minimumGain;const auto it=std::find_if(x.begin(),x.end(),[&](float a){return a/.2f>=initial+(1-initial)*.6321205588;});
        check(it!=x.end());std::cerr<<"transient_release_63pct_ms,"<<style<<','<<(it-x.begin()+1)*1000.0/rate<<'\n';
    }
}
