// SPDX-License-Identifier: AGPL-3.0-only
#include "engine/dsp/NativeProgramLoudness.h"
#include <cstdlib>
#include <iostream>
#include <numbers>
using armix::dsp::NativeProgramLoudness;
static void check(bool ok,const char* s){if(!ok){std::cerr<<"FAIL "<<s<<'\n';std::exit(1);}}
int main(){
    NativeProgramLoudness meter;
    constexpr unsigned n=480;
    std::array<float,n> l{},r{};
    std::uint64_t frame=0;
    const auto feed=[&](double db,double hz,unsigned blocks,double phase=0.0){
        const double a=std::pow(10.0,db/20);
        for(unsigned b=0;b<blocks;++b){
            for(unsigned i=0;i<n;++i)l[i]=r[i]=static_cast<float>(a*std::sin(2*std::numbers::pi*hz*(frame+i)/48000+phase));
            check(meter.process(l.data(),r.data(),n,frame),"feed");frame+=n;
        }
    };
    check(!meter.prepare(32000,2,1)&&!meter.read().supported,"unqualified rate");
    check(meter.prepare(48000,2,2),"prepare");
    feed(-20,997,39);check(!meter.read().momentaryValid,"startup M");
    feed(-20,997,261);auto a=meter.read();
    check(a.momentaryValid&&a.shortTermValid&&a.integratedValid&&a.truePeakValid,"valid windows");
    check(std::abs(a.momentary+20)<0.1&&std::abs(a.shortTerm+20)<0.1&&std::abs(a.integrated+20)<0.1,"stereo 997 Hz");
    check(std::abs(a.truePeak+20)<0.2,"997 Hz TP");
    std::cout<<"997 Hz stereo: M="<<a.momentary<<" S="<<a.shortTerm<<" I="<<a.integrated<<" TP="<<a.truePeak<<'\n';
    meter.prepare(48000,1,3);frame=0;feed(-20,997,300);a=meter.read();check(std::abs(a.integrated+23.01)<0.1,"mono weighting");
    meter.prepare(48000,2,4);frame=0;feed(-1,12000,100,std::numbers::pi/4);a=meter.read();
    check(a.truePeak>-1.3&&a.truePeak<0,"intersample detection");std::cout<<"12 kHz shifted TP="<<a.truePeak<<'\n';
    const auto lraCase=[&](std::initializer_list<double> levels,double expected){
        meter.prepare(48000,2,5);frame=0;for(double d:levels)feed(d,1000,2000);
        auto result=meter.read();check(result.lraValid&&std::abs(result.lra-expected)<=1.0,"EBU synthetic LRA");
        std::cout<<"LRA expected="<<expected<<" measured="<<result.lra<<" I="<<result.integrated<<'\n';
    };
    lraCase({-20,-30},10);lraCase({-20,-15},5);lraCase({-40,-20},20);lraCase({-50,-35,-20,-35,-50},15);
    meter.prepare(48000,2,6);frame=0;l.fill(0);r.fill(0);
    for(unsigned i=0;i<300;++i){check(meter.process(l.data(),r.data(),n,frame),"silence");frame+=n;}
    a=meter.read();check(a.momentaryValid&&a.momentary==NativeProgramLoudness::unavailable&&!a.integratedValid&&a.truePeakValid&&a.truePeak==NativeProgramLoudness::unavailable,"silence semantics");
    check(meter.process(l.data(),r.data(),n,frame+n),"gap");a=meter.read();check(a.gaps==1&&a.segment==2&&a.frames==n&&!a.momentaryValid,"gap restart");
    l[0]=NAN;check(!meter.process(l.data(),r.data(),n,frame+2*n),"invalid PCM");check(meter.read().gaps==2&&meter.read().frames==0,"invalid restart");
    meter.prepare(48000,2,7);l.fill(0);r.fill(0);l[0]=1;check(meter.process(l.data(),r.data(),1,0),"one frame");check(!meter.read().truePeakValid,"insufficient TP");meter.finish();a=meter.read();check(a.truePeakValid&&a.frames==1&&!a.momentaryValid,"tail flush without padding energy");check(!meter.process(l.data(),r.data(),1,1),"finalized guard");
    for(unsigned rate:{44100u,48000u,88200u,96000u,176400u,192000u}){
        check(meter.prepare(rate,2,8),"standard rate");std::uint64_t at=0;
        for(unsigned b=0;b<rate*3/n;++b){
            for(unsigned i=0;i<n;++i)l[i]=r[i]=static_cast<float>(0.1*std::sin(2*std::numbers::pi*997*(at+i)/rate));
            check(meter.process(l.data(),r.data(),n,at),"rate tone");at+=n;
        }
        const auto count=static_cast<unsigned>(rate*3-at);
        for(unsigned i=0;i<count;++i)l[i]=r[i]=static_cast<float>(0.1*std::sin(2*std::numbers::pi*997*(at+i)/rate));
        check(meter.process(l.data(),r.data(),count,at),"rate tail");meter.finish();a=meter.read();
        check(a.momentaryValid&&a.shortTermValid&&a.integratedValid&&a.truePeakValid,"rate validity");
        check(std::abs(a.integrated+20)<0.1&&std::abs(a.truePeak+20)<0.2,"rate tone accuracy");
        std::cout<<"rate="<<rate<<" I="<<a.integrated<<" TP="<<a.truePeak<<'\n';
    }
    std::cout<<"PASS six rate candidates, M/S/I/TP, four synthetic LRA cases, mono, startup/silence, gaps/reset and tail; bytes="<<sizeof(NativeProgramLoudness)<<'\n';
}
