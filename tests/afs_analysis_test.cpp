// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/lms/AfsAnalysis.h"
#include <iostream>
using namespace armix::lms::afs;
int main(){
    Analysis a; a.reset(48000.);std::array<float,Analysis::hop> l{},r{};
    unsigned hits=0;double freq=0.;std::size_t t=0;Analysis::Result result;
    for(int block=0;block<60;++block){for(std::size_t i=0;i<l.size();++i,++t){l[i]=float(.2*std::sin(2.*std::numbers::pi*1000.*t/48000.));r[i]=-l[i];}result=a.push(l,r,true);if(result.candidate)++hits;}
    if(hits||!result.ready||*std::max_element(result.spectrum.begin(),result.spectrum.end())< -16.f)return 1;
    const auto program=a.programSpectrum();const auto peak=*std::max_element(program.begin(),program.end());
    if(std::abs(peak-20.*std::log10(.2))>1.5)return 5;
    a.reset(48000.);t=0;
    for(int block=0;block<36;++block){for(std::size_t i=0;i<l.size();++i,++t){double amp=std::min(.35,.004*std::exp(double(t)/48000.*20.));l[i]=float(amp*std::sin(2.*std::numbers::pi*1371.3*t/48000.));r[i]=0.f;}result=a.push(l,r,true);if(result.candidate){++hits;freq=result.candidate->hz;}}
    if(!hits||std::abs(freq-1371.3)>3.)return 2;
    a.reset(48000.);l.fill(0);r.fill(0);for(int i=0;i<24;++i){result=a.push(l,r,true);if(result.candidate)return 3;}
    if(*std::max_element(result.spectrum.begin(),result.spectrum.end())!= -90.f)return 4;
    const auto quiet=a.programSpectrum();if(*std::max_element(quiet.begin(),quiet.end())!= -90.f)return 6;
    // Broadband program must carry the energy of multiple FFT bins instead of
    // the single largest bin. Compare the same PCM and untouched peak estimator.
    a.reset(48000.);t=0;std::uint32_t noise=42;
    for(int b=0;b<20;++b){for(std::size_t i=0;i<l.size();++i){noise=1664525u*noise+1013904223u;l[i]=.2f*(float(noise>>8)/8388608.f-1.f);r[i]=-l[i];}result=a.push(l,r,false,true);}
    const auto broadband=a.programSpectrum();double delta=0.;for(std::size_t i=100;i<120;++i)delta+=broadband[i]-result.spectrum[i];
    if(!result.ready||delta/20.<3.)return 7;
    std::cout<<"PASS synthetic sustained anti-phase tone, rising tone at "<<freq<<" Hz, silence; no acoustic qualification\n";
}
