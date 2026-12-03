// SPDX-License-Identifier: AGPL-3.0-only
#include "HarmonyWaveformModel.h"
#include "HarmonyV2Parameters.h"
#include <cassert>
#include <limits>
using namespace arsonmix::harmony_v2;
int main(){
    HarmonyWaveformModel m;
    const auto frame=HarmonyMeter::Frame{20000}|(HarmonyMeter::Frame{10000}<<16)|
        (HarmonyMeter::Frame{5000}<<32)|(HarmonyMeter::Frame{3000}<<48);
    const std::array<float,3> ratios{1.19f,1.5f,.8f};
    m.advance(frame,ratios,true,.034);
    assert(m.lanes()[0].level>.3f&&m.lanes()[0].level<.8f);
    for(int i=0;i<60;++i)m.advance(frame,ratios,true,1./60.);
    const auto steady=m.lanes();
    assert(steady[0].level>steady[1].level&&steady[1].level>steady[2].level);
    assert(steady[2].cycles>steady[1].cycles&&steady[3].cycles<steady[0].cycles);
    for(std::size_t n=0;n<HarmonyWaveformModel::points;++n)
        for(std::size_t i=0;i<4;++i)assert(std::isfinite(m.y(i,n))&&std::abs(m.y(i,n))<=1.f);
    m.advance(0,ratios,true,.03);
    assert(std::abs(m.lanes()[0].level-steady[0].level)<.001f);
    m.advance(frame,ratios,false,.05);
    assert(m.lanes()[0].level<steady[0].level&&m.lanes()[0].level>0.f);
    for(int i=0;i<120;++i)m.advance(frame,ratios,false,1./60.);
    for(const auto& lane:m.lanes())assert(lane.level==0.f);
    m.reset();
    m.advance(frame,{0,0,0},true,.1);
    assert(m.lanes()[0].level>0.f&&m.lanes()[1].level==0.f);
    assert(validValues(defaultValues()));
    for(const auto& p:factoryPresets)assert(validValues(p.values));
    auto invalid=defaultValues();invalid[2]=1.5f;assert(!validValues(invalid));
    invalid=defaultValues();invalid[5]=std::numeric_limits<float>::quiet_NaN();assert(!validValues(invalid));
}
