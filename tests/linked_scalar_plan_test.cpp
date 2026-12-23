// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/core/LinkedScalarPlan.h"
#include <cassert>
#include <limits>
using namespace armix::native_mixer;
int main(){
    using Op=LinkedScalarOp;
    auto result=planLinkedScalar(Op::fader,{{9007199254740993ULL,0,-9.},{3,0,-14.},{4,0,9.}},9007199254740993ULL,-3.);
    assert(result&&result->size()==3&&(*result)[0].next==-3.&&(*result)[1].next==-8.&&(*result)[2].next==10.);
    result=planLinkedScalar(Op::pan,{{1,0,-.5},{3,0,.25}},1,0.);
    assert(result&&result->size()==2&&(*result)[1].next==.75);
    result=planLinkedScalar(Op::inputGain,{{1,0,21.},{3,0,19.}},1,24.);
    assert(result&&(*result)[1].next==22.);
    result=planLinkedScalar(Op::mute,{{1,0,0.},{3,0,1.},{4,0,0.}},1,1.);
    assert(result&&result->size()==2&&(*result)[1].channel==4&&(*result)[1].next==1.);
    result=planLinkedScalar(Op::sendGain,{{1,9223372036854775808ULL,-15.},{3,17,-12.}},1,-20.);
    assert(result&&(*result)[0].edge==9223372036854775808ULL&&(*result)[1].edge==17&&(*result)[1].next==-17.);
    assert(!planLinkedScalar(Op::sendGain,{{1,2,-15.},{3,0,-12.}},1,-20.));
    assert(!planLinkedScalar(Op::fader,{{1,0,0.},{1,0,0.}},1,-6.));
    assert(!planLinkedScalar(Op::fader,{{2,0,0.},{1,0,0.}},1,-6.));
    assert(!planLinkedScalar(Op::pan,{{1,0,0.},{2,0,std::numeric_limits<double>::quiet_NaN()}},1,0.));
    std::vector<double> values{.5,.7,.8};bool rollback=false;
    assert(!executeLinkedScalarTransaction(values.size(),[&](auto i){if(i==2)return false;values[i]=1.;return true;},
        [&](auto i){values[i]=i==0?.5:.7;return true;},rollback));
    assert(rollback&&values[0]==.5&&values[1]==.7&&values[2]==.8);
    assert(executeLinkedScalarTransaction(values.size(),[&](auto i){values[i]=0.;return true;},
        [&](auto){return false;},rollback)&&rollback&&values[2]==0.);
}
