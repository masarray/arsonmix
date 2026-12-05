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
    ~EditorViewModel(){ finishAll();if(auditionOpen)cancelAudition(); }
    EditorViewModel(const EditorViewModel&)=delete;
    EditorViewModel& operator=(const EditorViewModel&)=delete;
    float value(Param p) const noexcept { return displayed[index(p)]; }
    bool editing(Param p) const noexcept { return active.test(index(p)); }
    void begin(Param p) {
        reconcileExternalState();
        const auto i=index(p);
        if(!active.test(i)){if(active.none())startHistory();port.begin(p);active.set(i);}
    }
    void edit(Param p,float requested) {
        reconcileExternalState();
        const auto i=index(p);const auto v=sanitize(p,requested);
        // Do not suppress a new user write if host automation changed the core.
        if(sanitize(p,port.read(p))!=v){
            const bool oneShot=!active.test(i);
            const bool standalone=oneShot&&active.none();
            if(standalone)startHistory();
            if(oneShot)port.begin(p);
            port.write(p,v);
            if(oneShot)port.end(p);
            if(standalone)commitHistory();
        }
        // During a gesture, local visual intent wins. After release, core wins.
        publish(p,active.test(i)?v:sanitize(p,port.read(p)));
        dirty.set(i); // force reconciliation of rejected/quantized edits
        refresh();
    }
    void end(Param p) {
        reconcileExternalState();
        const auto i=index(p);
        if(active.test(i)){active.reset(i);port.end(p);if(active.none())commitHistory();}
        refresh();dirty.set(i);
    }
    void finishAll(){for(std::size_t i=0;i<count;++i)if(active.test(i))end(static_cast<Param>(i));}
    void refresh() noexcept {
        reconcileExternalState();
        for(std::size_t i=0;i<count;++i)if(!active.test(i)){
            const auto p=static_cast<Param>(i);publish(p,sanitize(p,port.read(p)));
        }
    }
    bool canRestore() const noexcept {return port.canRestore();}
    bool auditioning() const noexcept {return auditionOpen;}
    bool audition(const Snapshot& s) {
        finishAll();if(!port.canRestore()||!validSnapshot(s))return false;
        const auto prior=port.capture();
        if(!port.restore(s))return false;
        if(!auditionOpen)auditionBefore=prior;
        auditionOpen=true;refresh();return true;
    }
    bool commitAudition(){
        reconcileExternalState();
        if(!auditionOpen)return false;
        finishAll();auditionOpen=false;
        if(auditionBefore!=port.capture())pushHistory(auditionBefore);
        refresh();return true;
    }
    bool cancelAudition(){
        reconcileExternalState();
        if(!auditionOpen)return false;
        finishAll();if(!port.restore(auditionBefore))return false;
        auditionOpen=false;refresh();return true;
    }
    Snapshot capture() const noexcept {return port.capture();}
    bool replace(const Snapshot& s) {
        finishAll();if(!port.canRestore()||!validSnapshot(s))return false;
        startHistory();if(!port.restore(s)){historyOpen=false;return false;}
        commitHistory();refresh();return true;
    }
    bool canUndo() const noexcept {return historyCount>0&&!auditionOpen;}
    bool undo(){
        reconcileExternalState();
        finishAll();if(auditionOpen||!historyCount||!port.canRestore())return false;
        const auto previous=(historyNext+history.size()-1)%history.size();
        if(!port.restore(history[previous]))return false;
        historyNext=previous;--historyCount;refresh();return true;
    }
    Mask takeChanges() noexcept {const auto result=dirty;dirty.reset();return result;}
private:
    // A host session load is a new authority epoch, not an automation
    // scalar. Discard old audition/undo state and close stale gestures.
    void reconcileExternalState() noexcept {
        const auto revision=port.externalStateRevision();
        if(revision==externalRevision)return;
        externalRevision=revision;
        for(std::size_t i=0;i<count;++i)if(active.test(i))port.end(static_cast<Param>(i));
        active.reset();historyOpen=false;auditionOpen=false;historyCount=historyNext=0;dirty.set();
    }
    void startHistory(){if(port.canRestore()&&!auditionOpen){before=port.capture();historyOpen=true;}}
    void commitHistory(){
        if(!historyOpen)return;
        historyOpen=false;
        if(before==port.capture())return;
        pushHistory(before);
    }
    void pushHistory(const Snapshot& s){
        history[historyNext]=s;historyNext=(historyNext+1)%history.size();
        historyCount=std::min(historyCount+1,history.size());
    }
    void publish(Param p,float v) noexcept {
        const auto i=index(p);
        if(!initialized.test(i)||displayed[i]!=v){displayed[i]=v;initialized.set(i);dirty.set(i);}
    }
    ParameterPort& port;
    std::array<float,count> displayed{};
    Mask active,dirty,initialized;
    std::array<Snapshot,32> history{};
    Snapshot before{},auditionBefore{};
    std::size_t historyNext=0,historyCount=0;
    std::uint64_t externalRevision=0;
    bool historyOpen=false,auditionOpen=false;
};
}
