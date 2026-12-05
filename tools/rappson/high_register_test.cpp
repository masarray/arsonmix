// SPDX-License-Identifier: AGPL-3.0-only
#include "dsp/Engine.h"
#include <cstdlib>
#include <iostream>
using namespace rappson::dsp;
static void req(bool ok,const char* why){if(!ok){std::cerr<<"HIGH_FAIL "<<why<<'\n';std::exit(1);}}
struct R {unsigned good=0,bad=0,missing=0;double error=0;};
static R track(double rate,double hz,PitchTracker::Analysis profile,bool fractional,float fundamental,float second,float third){
    PitchTracker p;p.prepare(rate,profile,true,fractional);
    R r;const unsigned n=static_cast<unsigned>(rate*.4),hop=static_cast<unsigned>(rate*.001);
    for(unsigned i=0;i<n;++i){
        const double phase=2.*pi*hz*i/rate;
        p.push(static_cast<float>(fundamental*std::sin(phase)+second*std::sin(2.*phase+.2)+third*std::sin(3.*phase+.4)),i,3);
        if(i<rate*.15||i%hop)continue;
        const auto o=p.latest();
        if(o.hz<=0||o.confidence<.84f){++r.missing;continue;}
        const double cents=1200.*std::log2(o.hz/hz);r.error+=std::abs(cents);
        if(std::abs(cents)<=35.)++r.good;else ++r.bad;
    }return r;
}
int main(){
    unsigned oldHigh=0,newHigh=0,oldLow=0,newLow=0,totalHigh=0,totalLow=0;
    for(double rate:{32000.,44100.,48000.,96000.,192000.})
        for(auto profile:{PitchTracker::Analysis::balanced,PitchTracker::Analysis::live}){
            for(double hz:{880.,990.,1059.8857528,1174.659,1300.}){
                const auto a=track(rate,hz,profile,false,.17f,.08f,.04f),b=track(rate,hz,profile,true,.17f,.08f,.04f);
                oldHigh+=a.good;newHigh+=b.good;totalHigh+=a.good+a.bad+a.missing;
                req(b.good>=a.good,"no high fixture regression");
                std::cout<<"HIGH_TRACK rate="<<rate<<" profile="<<static_cast<int>(profile)<<" hz="<<hz<<" old_good="<<a.good<<" new_good="<<b.good<<" old_bad="<<a.bad<<" new_bad="<<b.bad<<'\n';
            }
            for(double hz:{82.,110.,220.,440.,500.,530.,600.,650.}){
                // Dominant second harmonic; retain real fundamental, including
                // F0 whose erroneous octave candidate lies in the short-lag region.
                const auto a=track(rate,hz,profile,false,.065f,.18f,.04f),b=track(rate,hz,profile,true,.065f,.18f,.04f);
                oldLow+=a.good;newLow+=b.good;totalLow+=a.good+a.bad+a.missing;
                req(b.good>=a.good,"no fundamental/harmonic-veto regression");
            }
        }
    std::cout<<"HIGH_SUMMARY old_good="<<oldHigh<<" new_good="<<newHigh<<" high_total="<<totalHigh<<" low_old="<<oldLow<<" low_new="<<newLow<<" low_total="<<totalLow<<'\n';
    req(newHigh>oldHigh&&newLow>=oldLow,"high improvement and low noninferiority");
}
