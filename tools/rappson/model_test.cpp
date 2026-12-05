// SPDX-License-Identifier: AGPL-3.0-only
#include "ParameterIds.h"
#include "PitchDisplay.h"
#include <iostream>
#include <limits>
using namespace rappson;
int main() {
    unsigned failures=0;
    auto check=[&](bool x){if(!x)++failures;};
    PreviewPort p;
    check(readoutSafe());
    check(uniqueParameterIds());
    check(parameterId(Param::humanize)=="tune.humanize" && parameterId(Param::note11)=="scale.b");
    check(p.read(Param::retune)==3 && p.read(Param::humanize)==24);
    for(unsigned i=0;i<index(Param::count);++i) {
        auto id=static_cast<Param>(i);auto r=range(id);
        check(sanitize(id,-1000)==r.lo);
        check(sanitize(id,1000)==r.hi);
        check(sanitize(id,std::numeric_limits<float>::quiet_NaN())==r.initial);
        check(normalized(id,r.lo)==0 && normalized(id,r.hi)==1);
    }
    check(scaleMask(0,0)==0xAB5 && scaleMask(3,0)==0x5AD);
    p.write(Param::key,0);p.write(Param::scale,2);
    for(unsigned i=0;i<12;++i)check(p.read(offset(Param::note0,i))==1);
    for(unsigned i=0;i<12;++i)p.write(offset(Param::note0,i),0);
    unsigned enabled=0;for(unsigned i=0;i<12;++i)enabled+=p.read(offset(Param::note0,i))>0;
    check(enabled==1);
    p.write(Param::humanize,100);check(p.read(Param::humanize)==100);
    p.write(Param::output,3.04f);check(std::abs(p.read(Param::output)-3)<.001f);
    PitchRegister reg;
    check(reg.base()==48&&reg.slot(57)==9&&reg.slot(69)==21&&reg.slot(81)==-1);
    check(reg.follow(45)&&reg.base()==36&&reg.slot(45)==9);
    check(reg.follow(81)&&reg.base()==60&&reg.slot(81)==21&&!reg.follow(75));
    check(PitchRegister::midi(110.f)==45&&PitchRegister::midi(880.f)==81&&PitchRegister::midi(0.f)==-1);
    PitchDisplay trace;
    MeterFrame a{440.f,20.f,.2f,.2f,69,0,true,false,true,true};
    trace.push(a);check(trace.size()==1&&trace.at(0).valid&&trace.at(0).correcting&&std::abs(trace.at(0).command-69.2f)<.001f);
    const float axis=trace.low();a.hz=442.f;trace.push(a);check(trace.low()==axis);
    auto gap=a;gap.voiced=false;gap.hz=0;trace.push(gap);trace.push(a);check(trace.bridges(2));
    gap.input=0;trace.push(gap);trace.push(a);check(!trace.bridges(4));
    gap.input=.2f;trace.push(gap);trace.push(gap);trace.push(a);check(!trace.bridges(6)&&!trace.bridges(7));
    a.correctionEnabled=false;trace.push(a);check(!trace.at(trace.size()-1).correcting&&trace.at(trace.size()-1).command==trace.at(trace.size()-1).input);
    for(int i=0;i<100;++i)trace.push(a);
    check(trace.size()==PitchDisplay::capacity);trace.push({});check(trace.size()==0);
    MeterMailbox mail;MeterFrame observed{};std::uint32_t revision=0;a.correctionEnabled=true;
    mail.publish(a);check(mail.read(observed,revision)&&observed.correctionEnabled&&!mail.read(observed,revision));
    std::cout<<"RappSon model failures: "<<failures<<"\n";return failures?1:0;
}
