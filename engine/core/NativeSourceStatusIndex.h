// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "DynamicPreparedMixerBlock.h"
#include "NativePcmSourceIdentity.h"
#include <unordered_map>

namespace armix::mixer {
// Borrowed for one synchronous CONTROL readback only. No persisted state,
// no render-thread lookup, no ownership or source admission changes.
class NativeSourceStatusIndex final {
    struct Entry {
        const DynamicSourcePatch* visible=nullptr;
        bool physical=false;
    };
    std::unordered_map<std::uint64_t,Entry> byId;
public:
    explicit NativeSourceStatusIndex(const std::vector<DynamicSourcePatch>& sources){
        byId.reserve(sources.size());
        for(const auto& source:sources){
            auto& entry=byId[source.id.value];
            if(source.kind==DynamicSourceKind::physical)entry.physical=true;
            if(!entry.visible && !(source.kind==DynamicSourceKind::playerDeck &&
                    source.deckId==parkedApplicationPcmSourceId))
                entry.visible=&source; // preserve first non-parked source in graph order
        }
    }
    bool hasPhysical(ChannelId id)const noexcept{
        const auto it=byId.find(id.value);
        return it!=byId.end()&&it->second.physical;
    }
    const DynamicSourcePatch* visible(ChannelId id)const noexcept{
        const auto it=byId.find(id.value);
        return it==byId.end()?nullptr:it->second.visible;
    }
};
}
