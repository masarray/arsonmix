// SPDX-License-Identifier: AGPL-3.0-only
#include "../engine/core/SmartMediaChannelPolicy.h"
#include <cassert>
using namespace armix::mixer;
int main(){
    DynamicChannelRoster r;
    std::array<ChannelEdit,5> edits{};
    for(std::size_t i=0;i<edits.size();++i){
        edits[i].kind=ChannelEdit::Kind::add;edits[i].position=i;
        edits[i].role=i==0?ChannelRole::main:ChannelRole::input;
        edits[i].format=ProcessingFormat::stereo;edits[i].text="Track";
        edits[i].connectMainOnCreate=i!=0;
    }
    auto made=r.edit(0,edits);assert(made.ok()&&made.createdIds.size()==5);
    const auto a=made.createdIds[1],b=made.createdIds[2],c=made.createdIds[3],d=made.createdIds[4];
    using A=SmartMediaChannelPlan::Action;
    std::vector<DynamicSourcePatch> sources;
    auto pick=[&](unsigned deck){return planSmartMediaChannel(r,sources,deck,[](ChannelId){return false;});};
    assert(pick(3).action==A::reuse&&pick(3).channel==b);
    // An occupied CH02 is never stolen. An existing Browser route wins
    // over a newly empty slot and needs no additional graph publication.
    sources.push_back({b,0,1,true});
    assert(pick(3).action==A::reuse&&pick(3).channel==c);
    sources.clear();
    assert(planSmartMediaChannel(r,sources,3,[&](ChannelId id){return id==b;}).channel==c);
    sources.push_back({b,-1,-1,true,DynamicSourceKind::playerDeck,3});
    assert(pick(3).action==A::existing&&pick(3).channel==b);
    assert(pick(1).channel==c);
    sources.push_back({c,0,1,true});
    assert(pick(1).channel==d);
    auto reserved=planSmartMediaChannel(r,sources,1,[&](ChannelId id){return id==d;});
    assert(reserved.channel==a);
    sources.push_back({a,2,3,true});sources.push_back({d,-1,-1,true,DynamicSourceKind::playerDeck,2});
    assert(pick(1).action==A::create);
    assert(pick(2).action==A::existing&&pick(2).channel==d);
    assert(pick(0).action==A::unavailable);
}
