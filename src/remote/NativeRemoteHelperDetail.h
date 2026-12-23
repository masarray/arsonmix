// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/remote/RemoteDetailContract.h"
#include "../native_mixer/CanonicalMixerProjection.h"
namespace armix::remote {
struct HelperFxSlot final {
    std::uint32_t slot=0;juce::String instance,name,catalog;
    std::optional<bool> bypassed;bool canPower=false,canRemove=false,canMove=false,canParams=false;
    bool operator==(const HelperFxSlot&)const=default;
};
struct HelperRouteEdge final {
    std::uint64_t id=0,to=0;juce::String target,tap;float gainDb=-60;
    bool primary=false,enabled=false,canRemove=false,canTap=false,canGain=false,canEnable=false;
    bool operator==(const HelperRouteEdge&)const=default;
};
struct HelperRouteTarget final {
    std::uint64_t id=0;juce::String name,role;bool canPrimary=false,canSend=false;
    bool operator==(const HelperRouteTarget&)const=default;
};
struct HelperCatalogEntry final {juce::String id,name;bool operator==(const HelperCatalogEntry&)const=default;};
struct HelperDetailReadback final {
    Revision context{};std::uint64_t revision=0,channel=0,fence=0;bool live=false;
    juce::String name,role;std::optional<bool> rackBypassed;
    bool canRackPower=false,canAddFx=false,canRoutePrimary=false,canAddSend=false;
    std::vector<HelperFxSlot> fx;std::vector<HelperRouteEdge> edges;
    std::vector<HelperRouteTarget> targets;std::vector<HelperCatalogEntry> catalog;
    bool sameView(const HelperDetailReadback& x)const{
        return context==x.context&&channel==x.channel&&fence==x.fence&&live==x.live&&name==x.name&&role==x.role&&
            rackBypassed==x.rackBypassed&&canRackPower==x.canRackPower&&canAddFx==x.canAddFx&&
            canRoutePrimary==x.canRoutePrimary&&canAddSend==x.canAddSend&&fx==x.fx&&edges==x.edges&&targets==x.targets&&catalog==x.catalog;
    }
};
struct HelperDetailAck final {std::uint64_t ticket=0;bool accepted=false;std::uint64_t minReadbackRevision=0;};
inline bool detailBool(const juce::var& j,const char* key){return j.getProperty(key,{})==juce::var(true);}
inline bool detailRevision(const juce::var& j,Revision& out){
    using armix::native_mixer::decimalId;
    const auto w=decimalId(j.getProperty("workspace",{}),true),d=decimalId(j.getProperty("device",{})),
        g=decimalId(j.getProperty("graph",{})),r=decimalId(j.getProperty("roster",{}));
    if(!w||!d||!g||!r)return false;
    out={*w,*d,*g,*r};return true;
}
inline bool detailText(const juce::var& j,const char* key,juce::String& text,int maximum,bool token=false){
    const auto value=j.getProperty(key,{});if(!value.isString())return false;
    text=value.toString();if(text.length()>maximum)return false;
    if(token){DetailToken<128> t;return t.assign(text.toStdString());}
    return true;
}
// Parse one bounded page into a single same-context accepted detail view.
// A mixed-revision or malformed page is never published to the helper UI.
inline bool appendDetailPage(HelperDetailReadback& out,const juce::var& j,std::uint64_t channel,std::uint64_t page,bool& more){
    using armix::native_mixer::decimalId;using armix::native_mixer::finiteNumber;
    if(j.getProperty("schema",{})!=juce::var("arsonlink.detail.v1"))return false;
    Revision r;const auto id=decimalId(j.getProperty("channel",{})),pn=decimalId(j.getProperty("page",{}),true),
        fence=decimalId(j.getProperty("fence",{}));const auto hasMore=j.getProperty("more",{});
    if(!id||*id!=channel||!pn||*pn!=page||!fence||!detailRevision(j,r)||!hasMore.isBool()||!detailBool(j,"live"))return false;
    if(!page){
        out.context=r;out.channel=*id;out.fence=*fence;out.live=true;
        if(!detailText(j,"name",out.name,48)||!detailText(j,"role",out.role,24))return false;
        const auto bypass=j.getProperty("rackBypassed",{});if(bypass.isBool())out.rackBypassed=bool(bypass);
        out.canRackPower=detailBool(j,"canRackPower");out.canAddFx=detailBool(j,"canAddFx");
        out.canRoutePrimary=detailBool(j,"canRoutePrimary");out.canAddSend=detailBool(j,"canAddSend");
    }else if(out.context!=r||out.channel!=*id||out.fence!=*fence)return false;
    const auto fx=j.getProperty("fx",{}),edges=j.getProperty("edges",{}),targets=j.getProperty("targets",{}),catalog=j.getProperty("catalog",{});
    if(!fx.isArray()||fx.size()>8||!edges.isArray()||edges.size()>64||!targets.isArray()||targets.size()>32||
       !catalog.isArray()||catalog.size()>16||(page&&(fx.size()||edges.size())))return false;
    for(const auto& v:*fx.getArray()){
        HelperFxSlot slot;const auto n=v.getProperty("slot",{});
        if(!n.isInt()||int(n)<0||int(n)>=8||std::size_t(int(n))!=out.fx.size()||
           !detailText(v,"instance",slot.instance,128,true)||!detailText(v,"name",slot.name,48)||!detailText(v,"catalog",slot.catalog,128,true))return false;
        slot.slot=std::uint32_t(int(n));const auto bypass=v.getProperty("bypassed",{});if(bypass.isBool())slot.bypassed=bool(bypass);
        slot.canPower=detailBool(v,"canPower");slot.canRemove=detailBool(v,"canRemove");slot.canMove=detailBool(v,"canMove");slot.canParams=detailBool(v,"canParams");
        if((slot.canPower||slot.canRemove||slot.canMove||slot.canParams)&&slot.instance.isEmpty())return false;
        out.fx.push_back(std::move(slot));
    }
    for(const auto& v:*edges.getArray()){
        HelperRouteEdge edge;auto eid=decimalId(v.getProperty("id",{})),to=decimalId(v.getProperty("to",{}));
        const auto gain=finiteNumber(v.getProperty("gainDb",{}));
        if(!eid||!to||!gain||*gain< -60||*gain>12||!detailText(v,"target",edge.target,48)||!detailText(v,"tap",edge.tap,16)||
           (edge.tap!="PRE_FADER"&&edge.tap!="POST_FADER")||
           std::any_of(out.edges.begin(),out.edges.end(),[&](const auto& e){return e.id==*eid;}))return false;
        edge.id=*eid;edge.to=*to;edge.gainDb=float(*gain);edge.primary=detailBool(v,"primary");
        edge.enabled=detailBool(v,"enabled");edge.canRemove=detailBool(v,"canRemove");
        edge.canTap=detailBool(v,"canTap");edge.canGain=detailBool(v,"canGain");edge.canEnable=detailBool(v,"canEnable");
        if(edge.primary&&(edge.canRemove||edge.canTap||edge.canGain||edge.canEnable))return false;
        out.edges.push_back(std::move(edge));
    }
    for(const auto& v:*targets.getArray()){
        HelperRouteTarget target;const auto tid=decimalId(v.getProperty("id",{}));
        if(!tid||*tid==channel||out.targets.size()>=1024||!detailText(v,"name",target.name,48)||!detailText(v,"role",target.role,24)||
            std::any_of(out.targets.begin(),out.targets.end(),[&](const auto& t){return t.id==*tid;}))return false;
        target.id=*tid;target.canPrimary=detailBool(v,"canPrimary");target.canSend=detailBool(v,"canSend");
        out.targets.push_back(std::move(target));
    }
    for(const auto& v:*catalog.getArray()){
        HelperCatalogEntry entry;if(out.catalog.size()>=128||!detailText(v,"id",entry.id,128,true)||entry.id.isEmpty()||
            !detailText(v,"name",entry.name,48)||std::any_of(out.catalog.begin(),out.catalog.end(),[&](const auto& e){return e.id==entry.id;}))return false;
        out.catalog.push_back(std::move(entry));
    }
    more=bool(hasMore);return true;
}
inline bool admittedDetailCommand(const HelperDetailReadback& d,const DetailIntent& q){
    if(!d.live||q.channel!=d.channel||q.fence!=d.fence||q.observed!=d.context||!validDetail(q))return false;
    const auto slot=q.slot<d.fx.size()?&d.fx[q.slot]:nullptr;
    const auto token=juce::String::fromUTF8(q.instance.data.data(),q.instance.size);
    const auto cat=juce::String::fromUTF8(q.catalog.data.data(),q.catalog.size);
    const auto e=std::find_if(d.edges.begin(),d.edges.end(),[&](const auto& x){return x.id==q.edge;});
    const auto t=std::find_if(d.targets.begin(),d.targets.end(),[&](const auto& x){return x.id==q.destination;});
    switch(q.kind){
        case DetailKind::rackPower:return d.canRackPower&&d.rackBypassed&&*d.rackBypassed==q.enabled;
        case DetailKind::slotPower:return slot&&slot->instance==token&&slot->canPower&&slot->bypassed&&*slot->bypassed==q.enabled;
        case DetailKind::addFx:return d.canAddFx&&q.slot==d.fx.size()&&
            std::any_of(d.catalog.begin(),d.catalog.end(),[&](const auto& x){return x.id==cat;});
        case DetailKind::removeFx:return slot&&slot->instance==token&&slot->canRemove;
        case DetailKind::moveFx:return slot&&slot->instance==token&&slot->canMove&&q.toSlot<d.fx.size();
        case DetailKind::routePrimary:return d.canRoutePrimary&&t!=d.targets.end()&&t->canPrimary;
        case DetailKind::addSend:return d.canAddSend&&t!=d.targets.end()&&t->canSend;
        case DetailKind::removeSend:return e!=d.edges.end()&&!e->primary&&e->canRemove;
        case DetailKind::sendTap:return e!=d.edges.end()&&!e->primary&&e->canTap;
        case DetailKind::sendGain:return e!=d.edges.end()&&!e->primary&&e->canGain;
        case DetailKind::sendEnabled:return e!=d.edges.end()&&!e->primary&&e->canEnable;
    }
    return false;
}
} // namespace armix::remote
