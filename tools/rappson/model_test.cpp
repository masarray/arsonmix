// SPDX-License-Identifier: AGPL-3.0-only
#include "ParameterIds.h"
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
    std::cout<<"RappSon model failures: "<<failures<<"\n";return failures?1:0;
}
