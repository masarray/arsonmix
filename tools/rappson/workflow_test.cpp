// SPDX-License-Identifier: AGPL-3.0-only
#include "PresetState.h"
#include "EditorViewModel.h"
#include <iostream>
using namespace rappson;
int main(){
    unsigned failures=0,checks=0;auto check=[&](bool ok){++checks;if(!ok){++failures;std::cerr<<"failed "<<checks<<'\n';}};
    for(unsigned i=0;i<24;++i){
        auto o=decodeOrder(i);check(encodeOrder(o)==i);
        for(unsigned from=0;from<4;++from)for(unsigned to=0;to<4;++to){
            auto n=moveFx(o,from,to);check(n[to]==o[from]&&encodeOrder(n)<24);
        }
    }
    check(encodeOrder({0,0,1,2})==24);
    for(unsigned t=0;t<fxTopologyCount;++t){
        check(withFxOrder(t,decodeOrder(t))==t);
        for(unsigned a=0;a<4;++a){
            const auto removed=removeFx(t,a);
            check(!fxPresent(removed,a)&&decodeOrder(removed)==decodeOrder(t));
            for(unsigned slot=0;slot<4;++slot){
                const auto changed=replaceFx(t,slot,a);
                check(changed<fxTopologyCount&&decodeOrder(changed)[slot]==a&&fxPresent(changed,a));
                check(absentFx(withFxOrder(t,moveFx(decodeOrder(t),slot,a)))==absentFx(t));
            }
        }
    }
    PreviewPort p;p.write(Param::fxX3,71);p.write(Param::mix0,17);
    p.write(Param::fxOrder,static_cast<float>(encodeOrder(moveFx(decodeOrder(0),0,3))));
    check(p.read(Param::fxX3)==71&&p.read(Param::mix0)==17);
    p.write(Param::fxSelected,6);check(p.read(Param::fxSelected)==6);
    for(unsigned i=0;i<factoryNames.size();++i){
        auto s=factoryPreset(i);auto encoded=encodeSnapshot(s);Snapshot decoded{};
        check(!encoded.empty()&&decodeSnapshot(encoded,decoded)&&decoded==s);
        check(p.restore(decoded)&&p.capture()==s);
        auto unchanged=decoded;
        check(!decodeSnapshot(encoded+"global.mix=9\n",decoded)&&decoded==unchanged);
        check(!decodeSnapshot(encoded.substr(0,encoded.size()-1),decoded)&&decoded==unchanged);
        check(!decodeSnapshot("RAPPSON_STATE_2\n",decoded)&&decoded==unchanged);
        s[index(Param::humanize)]=101;check(!p.restore(s)&&p.capture()==unchanged);
    }
    {EditorViewModel vm(p);auto before=p.capture();vm.begin(Param::fxX0);vm.begin(Param::fxY0);vm.edit(Param::fxX0,-12);vm.edit(Param::fxY0,149);vm.end(Param::fxX0);vm.end(Param::fxY0);check(vm.canUndo()&&vm.undo()&&p.capture()==before);check(vm.replace(factoryPreset(1))&&p.capture()==factoryPreset(1));check(vm.undo()&&p.capture()==before);}
    {EditorViewModel vm(p);const auto before=p.capture();
        check(vm.audition(factoryPreset(1))&&vm.auditioning());
        check(vm.audition(factoryPreset(3))&&p.capture()==factoryPreset(3));
        vm.edit(Param::humanize,67);check(vm.cancelAudition()&&p.capture()==before&&!vm.canUndo());
        check(vm.audition(factoryPreset(2))&&vm.commitAudition()&&vm.canUndo());
        check(vm.undo()&&p.capture()==before);
    }
    {const auto before=p.capture();{EditorViewModel vm(p);vm.audition(factoryPreset(1));}check(p.capture()==before);}
    for(unsigned n=0;n<motionPatterns.size();++n){
        auto s=p.capture();for(unsigned i=0;i<8;++i)s[index(offset(Param::step0,i))]=static_cast<float>(motionPatterns[n][i]);
        check(motionPatternIndex(s)==static_cast<int>(n));
    }
    auto s=p.capture();for(unsigned i=0;i<12;++i)s[index(offset(Param::note0,i))]=0;
    check(!p.restore(s));
    std::cout<<"RappSon workflow checks: "<<checks<<", failures: "<<failures<<'\n';return failures?1:0;
}
