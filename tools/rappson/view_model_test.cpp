// SPDX-License-Identifier: AGPL-3.0-only
#include "EditorViewModel.h"
#include <iostream>
#include <limits>
using namespace rappson;
struct Spy final:ParameterPort {
    PreviewPort model;
    unsigned writes=0,begins=0,ends=0;
    float read(Param p) const noexcept override{return model.read(p);}
    void write(Param p,float v) override{++writes;model.write(p,v);}
    void begin(Param) override{++begins;}
    void end(Param) override{++ends;}
};
int main(){
    unsigned failed=0,checks=0;
    auto check=[&](bool b){++checks;if(!b){++failed;std::cerr<<"failed check "<<checks<<'\n';}};
    Spy p;
    {
        EditorViewModel vm(p);check(vm.takeChanges().all());
        for(int i=0;i<10000;++i){vm.refresh();check(vm.takeChanges().none());}
        vm.begin(Param::humanize);vm.begin(Param::humanize);check(p.begins==1);
        vm.edit(Param::humanize,100);check(vm.value(Param::humanize)==100&&p.read(Param::humanize)==100);
        vm.edit(Param::humanize,100);check(p.writes==1);
        p.model.write(Param::humanize,12);vm.refresh();check(vm.value(Param::humanize)==100);
        vm.edit(Param::humanize,100);check(p.writes==2&&p.read(Param::humanize)==100);
        p.model.write(Param::humanize,17);vm.end(Param::humanize);vm.end(Param::humanize);
        check(vm.value(Param::humanize)==17&&p.ends==1);
        vm.takeChanges();p.model.write(Param::mix,33);p.model.write(Param::mix,55);vm.refresh();
        auto mask=vm.takeChanges();check(mask.count()==1&&mask.test(index(Param::mix))&&vm.value(Param::mix)==55);
        vm.edit(Param::scale,2);check(vm.takeChanges().count()>1);
        for(unsigned i=0;i<12;++i)vm.edit(offset(Param::note0,i),0);
        check(vm.value(Param::note11)==1&&p.read(Param::note11)==1);
        vm.edit(Param::retune,std::numeric_limits<float>::quiet_NaN());check(vm.value(Param::retune)==3);
        vm.begin(Param::retune);vm.begin(Param::mix);vm.edit(Param::retune,72);
    }
    check(p.begins==p.ends);
    for(int i=0;i<10000;++i){EditorViewModel vm(p);vm.begin(Param::retune);vm.edit(Param::retune,static_cast<float>(i%101));}
    check(p.begins==p.ends);
    // Session recall invalidates local audition and undo history.
    struct HostEpoch final:ParameterPort {
        PreviewPort state;std::uint64_t epoch=0;unsigned began=0,ended=0;
        float read(Param p)const noexcept override{return state.read(p);}
        void write(Param p,float v)override{state.write(p,v);}
        void begin(Param)override{++began;}void end(Param)override{++ended;}
        bool canRestore()const noexcept override{return true;}
        bool restore(const Snapshot& s)override{return state.restore(s);}
        std::uint64_t externalStateRevision()const noexcept override{return epoch;}
    } host;
    {
        EditorViewModel vm(host);
        vm.edit(Param::humanize,33);check(vm.canUndo());
        auto s=host.capture();s[index(Param::retune)]=80;
        check(vm.audition(s));vm.begin(Param::mix);
        host.state.write(Param::retune,12);++host.epoch;
        check(!vm.cancelAudition()&&!vm.canUndo()&&host.read(Param::retune)==12);
        vm.refresh();check(vm.value(Param::retune)==12&&host.began==host.ended);
    }
    check(host.read(Param::retune)==12);
    std::cout<<"RappSon VM checks: "<<checks<<", failures: "<<failed<<"\n";
    return failed?1:0;
}
