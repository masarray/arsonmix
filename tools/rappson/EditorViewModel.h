// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "ParameterPort.h"
#include <bitset>

namespace rappson {
// Message-thread only. Projection is a display cache, never a DSP authority.
// Coalesce display invalidation, not host automation or momentary events.
class EditorViewModel final {
public:
    static constexpr auto count=index(Param::count);
    using Mask=std::bitset<count>;
    explicit EditorViewModel(ParameterPort& p):port(p) { refresh(); }
    ~EditorViewModel(){ finishAll(); }
    EditorViewModel(const EditorViewModel&)=delete;
    EditorViewModel& operator=(const EditorViewModel&)=delete;
    float value(Param p) const noexcept { return displayed[index(p)]; }
    bool editing(Param p) const noexcept { return active.test(index(p)); }
    void begin(Param p) {
        const auto i=index(p);
        if(!active.test(i)){port.begin(p);active.set(i);}
    }
    void edit(Param p,float requested) {
        const auto i=index(p);const auto v=sanitize(p,requested);
        // Do not suppress a new user write if host automation changed the core.
        if(sanitize(p,port.read(p))!=v){
            const bool oneShot=!active.test(i);
            if(oneShot)port.begin(p);
            port.write(p,v);
            if(oneShot)port.end(p);
        }
        // During a gesture, local visual intent wins. After release, core wins.
        publish(p,active.test(i)?v:sanitize(p,port.read(p)));
        dirty.set(i); // force reconciliation of rejected/quantized edits
        refresh();
    }
    void end(Param p) {
        const auto i=index(p);
        if(active.test(i)){active.reset(i);port.end(p);}
        refresh();dirty.set(i);
    }
    void finishAll(){for(std::size_t i=0;i<count;++i)if(active.test(i))end(static_cast<Param>(i));}
    void refresh() noexcept {
        for(std::size_t i=0;i<count;++i)if(!active.test(i)){
            const auto p=static_cast<Param>(i);publish(p,sanitize(p,port.read(p)));
        }
    }
    Mask takeChanges() noexcept {const auto result=dirty;dirty.reset();return result;}
private:
    void publish(Param p,float v) noexcept {
        const auto i=index(p);
        if(!initialized.test(i)||displayed[i]!=v){displayed[i]=v;initialized.set(i);dirty.set(i);}
    }
    ParameterPort& port;
    std::array<float,count> displayed{};
    Mask active,dirty,initialized;
};
}
