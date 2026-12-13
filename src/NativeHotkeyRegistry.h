// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
// This header is included from the mixer/FX translation unit. Win32's legacy
// min/max macros corrupt std::numeric_limits and std::min/max throughout JUCE
// and the DSP headers. Suppress them BEFORE any transitive Windows include.
#if defined(_WIN32) && !defined(NOMINMAX)
#define NOMINMAX 1
#endif
#include <juce_core/juce_core.h>
#include "../engine/soundpad/PreparedSoundPad.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>
#if defined(_WIN32)
#include <windows.h>
// Some consumers may have included windows.h before this service: make sure
// neither legacy macro escapes into the audio engine's source translation unit.
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#endif

// Control-thread only. Observe only configured keys without claiming or
// swallowing keyboard input; the existing JUCE mixer dispatcher owns actions.
// This class NEVER touches audio callbacks.
namespace armix::hotkey {
struct Mapping final {
    juce::String id, scope, sessionId, channelId, operation;
    int vk=0, modifiers=0;
    // Preserve the exact plugin instance, not merely the positional slot.
    int slot=-1;
    juce::String insertId;
    // H2: real hosted VST3 identity. Index/slot are discovery hints only.
    juce::String catalogId,paramId,paramName;
    int pad=-1;
};
inline bool sameChord(const Mapping& a,const Mapping& b) noexcept {
    return a.vk==b.vk&&a.modifiers==b.modifiers;
}
inline bool fxBypass(const Mapping& m) {
    return m.operation=="SET_FX_SLOT_BYPASS"||m.operation=="SET_FX_RACK_BYPASS";
}
// Deliberate whitelist: coordinated FX bypass only. Two actions may not
// address the same instance, or a rack and its own child. APP/Panic, SoundPad,
// mute/solo and ParamID operations remain exclusive.
inline bool canShareChord(const Mapping& a,const Mapping& b) {
    if(a.scope!="SESSION"||b.scope!="SESSION"||a.sessionId!=b.sessionId||
       !fxBypass(a)||!fxBypass(b)||a.id==b.id)return false;
    if(a.channelId!=b.channelId)return true;
    return a.operation=="SET_FX_SLOT_BYPASS"&&b.operation=="SET_FX_SLOT_BYPASS"&&
           a.insertId!=b.insertId;
}
// A primary key must be released before another trigger. Modifier changes,
// auto-repeat, held keys at activation and capture completion never fire.
struct PressEdge final {
    bool observed=false,down=false;
    bool observe(bool pressed,bool exactModifiers) noexcept {
        const bool fire=observed&&!down&&pressed&&exactModifiers;
        observed=true;down=pressed;
        return fire;
    }
};
class Registry final {
public:
    explicit Registry(juce::File home) : file_(home.getChildFile("hotkey-registry.v1.json")) {
        load();
    }
    ~Registry() { detach(); }
    Registry(const Registry&)=delete;
    Registry& operator=(const Registry&)=delete;

    static bool valid(const Mapping& m) {
        const bool key=(m.vk>=0x30&&m.vk<=0x39) ||
                       (m.vk>=0x41&&m.vk<=0x5a) ||
                       (m.vk>=0x60&&m.vk<=0x6f) || // numpad
                       (m.vk>=0x70&&m.vk<=0x87) || // F1–F24
                       (m.vk>=0x21&&m.vk<=0x28) ||
                       (m.vk>=0xba&&m.vk<=0xc0) ||
                       (m.vk>=0xdb&&m.vk<=0xdf) || m.vk==0xe2 ||
                       m.vk==0x08||m.vk==0x09||m.vk==0x0c||m.vk==0x0d||m.vk==0x13||
                       m.vk==0x14||m.vk==0x1b||m.vk==0x20||m.vk==0x2c||
                       m.vk==0x2d||m.vk==0x2e||m.vk==0x90||m.vk==0x91;
        const bool chord=(m.modifiers&~15)==0; // optional Alt/Ctrl/Shift/Win
        const bool fxSlot=m.operation=="SET_FX_SLOT_BYPASS";
        const bool fxParam=m.operation=="SET_FX_PARAM_TOGGLE"||
                           m.operation=="SET_FX_PARAM_UP"||
                           m.operation=="SET_FX_PARAM_DOWN";
        const bool soundPad=m.operation=="TRIGGER_SOUND_PAD";
        const bool command=m.operation=="PANIC_MUTE" || soundPad ||
                           m.operation=="SET_MUTE"||m.operation=="SET_SOLO"||m.operation=="SET_PFL"||
                           m.operation=="SET_FX_RACK_BYPASS"||fxSlot||fxParam;
        const bool hasInsert=m.slot>=0 && m.slot<8 && m.insertId.isNotEmpty() &&
                             m.insertId.length()<=128;
        const bool paramTarget=fxParam && hasInsert &&
            m.catalogId.isNotEmpty() && m.catalogId.length()<=512 &&
            m.paramId.isNotEmpty() && m.paramId.length()<=96 &&
            m.paramName.length()<=100 && !m.paramId.containsAnyOf("\r\n\t");
        const bool target=fxParam?paramTarget:
            fxSlot?(hasInsert&&m.catalogId.isEmpty()&&m.paramId.isEmpty()&&m.paramName.isEmpty()):
            (m.slot==-1&&m.insertId.isEmpty()&&
             m.catalogId.isEmpty()&&m.paramId.isEmpty()&&m.paramName.isEmpty());
        const bool app=m.scope=="APP" && (m.operation=="PANIC_MUTE" || soundPad) &&
                       m.channelId.isEmpty() && m.sessionId.isEmpty();
        const bool session=m.scope=="SESSION" && m.operation!="PANIC_MUTE" && !soundPad &&
                           m.channelId.containsOnly("0123456789") &&
                           m.channelId.isNotEmpty() && m.channelId!="0" &&
                           m.sessionId.isNotEmpty() && m.sessionId.length()<=48;
        return m.id.isNotEmpty()&&m.id.length()<=64 && key && chord &&
               command && target && (app||session) && (soundPad?
                   m.pad>=0 && static_cast<std::size_t>(m.pad)<armix::soundpad::PreparedSoundPad::pads &&
                   (m.modifiers!=0 || (m.vk!=0x20 && m.vk!=0x0d)):
                   m.pad==-1);
    }
    static juce::var encode(const Mapping& m) {
        auto out=juce::var(new juce::DynamicObject());
        auto* o=out.getDynamicObject();
        o->setProperty("id",m.id);o->setProperty("scope",m.scope);
        o->setProperty("sessionId",m.sessionId);
        o->setProperty("channelId",m.channelId);
        o->setProperty("operation",m.operation);
        o->setProperty("vk",m.vk);o->setProperty("modifiers",m.modifiers);
        if(m.operation=="TRIGGER_SOUND_PAD")o->setProperty("pad",m.pad);
        if(m.operation=="SET_FX_SLOT_BYPASS"||
           m.operation.startsWith("SET_FX_PARAM_")) {
            o->setProperty("slot",m.slot);
            o->setProperty("insertId",m.insertId);
            if(m.operation.startsWith("SET_FX_PARAM_")) {
                o->setProperty("catalogId",m.catalogId);
                o->setProperty("paramId",m.paramId);
                if(m.paramName.isNotEmpty())o->setProperty("paramName",m.paramName);
            }
        }
        return out;
    }
    static bool decode(const juce::var& v,Mapping& m) {
        if(!v.isObject())return false;
        auto field=[&](const char* name,juce::String& target) {
            const auto value=v.getProperty(name,{});
            if(!value.isString()||value.toString().length()>64)return false;
            target=value.toString();return true;
        };
        const auto vk=v.getProperty("vk",{}),mods=v.getProperty("modifiers",{});
        if(!field("id",m.id)||!field("scope",m.scope)||
           !field("sessionId",m.sessionId)||!field("channelId",m.channelId)||
           !field("operation",m.operation)||!vk.isInt()||!mods.isInt())return false;
        m.vk=static_cast<int>(vk);m.modifiers=static_cast<int>(mods);
        const auto pad=v.getProperty("pad",{});
        if(m.operation=="TRIGGER_SOUND_PAD"? !pad.isInt():!pad.isVoid())return false;
        m.pad=pad.isInt()?static_cast<int>(pad):-1;
        m.slot=-1;m.insertId.clear();m.catalogId.clear();
        m.paramId.clear();m.paramName.clear();
        const bool fxParam=m.operation.startsWith("SET_FX_PARAM_");
        if(m.operation=="SET_FX_SLOT_BYPASS"||fxParam) {
            const auto slot=v.getProperty("slot",{}),token=v.getProperty("insertId",{});
            if(!slot.isInt()||!token.isString()||token.toString().length()>128)
                return false;
            m.slot=static_cast<int>(slot);m.insertId=token.toString();
            if(fxParam) {
                const auto catalog=v.getProperty("catalogId",{});
                const auto parameter=v.getProperty("paramId",{});
                if(!catalog.isString()||!parameter.isString() ||
                   catalog.toString().length()>512||
                   parameter.toString().length()>96)return false;
                m.catalogId=catalog.toString();m.paramId=parameter.toString();
                const auto label=v.getProperty("paramName",{});
                if(!label.isVoid()){
                    if(!label.isString()||label.toString().length()>100)return false;
                    m.paramName=label.toString();
                }
            }else if(!v.getProperty("catalogId",{}).isVoid() ||
                     !v.getProperty("paramId",{}).isVoid()||
                     !v.getProperty("paramName",{}).isVoid())return false;
        } else if(!v.getProperty("slot",{}).isVoid() ||
                  !v.getProperty("insertId",{}).isVoid()||
                  !v.getProperty("catalogId",{}).isVoid()||
                  !v.getProperty("paramId",{}).isVoid()||
                  !v.getProperty("paramName",{}).isVoid())return false;
        return valid(m);
    }
    struct PortableRows final {juce::Array<juce::var> primary,shared;};
    static PortableRows encodeRows(std::span<const Mapping> mappings) {
        PortableRows rows;
        for(std::size_t i=0;i<mappings.size();++i) {
            const auto& m=mappings[i];
            bool extra=false;
            for(std::size_t j=0;j<i&&!extra;++j) {
                const auto& prior=mappings[j];
                extra=prior.scope==m.scope&&prior.sessionId==m.sessionId&&sameChord(prior,m);
            }
            (extra?rows.shared:rows.primary).add(encode(m));
        }
        return rows;
    }
    static bool decodeRows(const juce::var& first,const juce::var& extra,
                           std::size_t limit,std::vector<Mapping>& destination) {
        const auto* primary=first.getArray();
        const auto* shared=extra.getArray();
        if(!primary||(!extra.isVoid()&&!shared)||
           static_cast<std::size_t>(primary->size())+
                 (shared?static_cast<std::size_t>(shared->size()):0)>limit)
            return false;
        std::vector<Mapping> all;
        auto sameDomain=[](const Mapping& a,const Mapping& b){
            return a.scope==b.scope&&a.sessionId==b.sessionId&&sameChord(a,b);
        };
        for(const auto& row:*primary) {
            Mapping m;
            if(!decode(row,m)||std::any_of(all.begin(),all.end(),[&](const Mapping& prior){
                return prior.id==m.id||sameDomain(prior,m);
            }))return false;
            all.push_back(std::move(m));
        }
        if(shared)for(const auto& row:*shared) {
            Mapping m;
            if(!decode(row,m)||!std::any_of(all.begin(),all.begin()+primary->size(),[&](const Mapping& prior){
                return sameDomain(prior,m)&&canShareChord(prior,m);
            })||std::any_of(all.begin(),all.end(),[&](const Mapping& prior){
                return prior.id==m.id||(sameDomain(prior,m)&&!canShareChord(prior,m));
            }))return false;
            all.push_back(std::move(m));
        }
        destination=std::move(all);
        return true;
    }
    void setHandler(std::function<void(const Mapping&)> handler) {
        handler_=std::move(handler);
    }
    void setGroupHandler(std::function<void(std::span<const Mapping>)> handler) {
        groupHandler_=std::move(handler);
    }
    juce::String activeSession() const {return activeSession_;}
    void setCaptureMode(bool enabled) {
        if(capturing_==enabled)return;
        capturing_=enabled;
        rebuildActive();
    }
    bool captureMode() const noexcept {return capturing_;}
    // CONTROL authority independent of WebView's blur delivery. Called only
    // while capture is requested/active; no extra idle keyboard polling.
    bool captureWindowForeground() const noexcept {
#if defined(_WIN32)
        if(!window_)return false;
        const auto foreground=::GetForegroundWindow();
        const auto root=::GetAncestor(window_,GA_ROOT);
        return foreground&&root&&::GetAncestor(foreground,GA_ROOT)==root;
#else
        return false;
#endif
    }
    bool reconcileCaptureFocus(bool foreground) {
        if(!capturing_||foreground)return false;
        setCaptureMode(false); // new edge baseline; held capture chord cannot fire
        return true;
    }
    // Import is explicit only for opening .smix. Implicit restart recovery
    // keeps the newer crash-safe local journal instead of overwriting it with
    // an older checkpoint. An empty imported list intentionally clears keys.
    juce::String activateSession(juce::String id,
                                 const std::vector<Mapping>* imported=nullptr) {
        if(id==activeSession_ && !imported)return {};
        if(imported) {
            auto next=entries_;
            next.erase(std::remove_if(next.begin(),next.end(),
                [&id](const Mapping& m){return m.scope=="SESSION"&&m.sessionId==id;}),
                next.end());
            if(imported->size()>128)return "HOTKEY_LIMIT_REACHED";
            for(const auto& m:*imported) {
                if(!valid(m)||m.scope!="SESSION"||m.sessionId!=id)
                    return "INVALID_IMPORTED_HOTKEY";
                if(std::any_of(next.begin(),next.end(),
                    [&m](const Mapping& other){return other.id==m.id ||
                        (other.scope=="SESSION"&&other.sessionId==m.sessionId &&
                         sameChord(other,m)&&!canShareChord(other,m));}))
                    return "DUPLICATE_IMPORTED_HOTKEY";
                next.push_back(m);
            }
            if(next.size()>256)return "HOTKEY_LIMIT_REACHED";
            if(!save(next))return "HOTKEY_IMPORT_PERSISTENCE_FAILED";
            entries_=std::move(next);
        }
        activeSession_=std::move(id);
        rebuildActive();
        return {};
    }
    std::vector<Mapping> sessionEntries() const {
        std::vector<Mapping> result;
        for(const auto& m:entries_)if(m.scope=="SESSION"&&m.sessionId==activeSession_)
            result.push_back(m);
        return result;
    }
    juce::var snapshot() const {
        auto o=juce::var(new juce::DynamicObject());
        o.getDynamicObject()->setProperty("schema","arsonmix.hotkey-registry.v1");
        o.getDynamicObject()->setProperty("sessionId",activeSession_);
        juce::Array<juce::var> rows;
        for(const auto& m:entries_)if(active(m)) {
            auto row=encode(m);
            row.getDynamicObject()->setProperty("status",
                registered(m.id)?"REGISTERED":
                shadowedByPanic(m)?"SHADOWED_BY_PANIC":
                shadowedBySoundPad(m)?"SHADOWED_BY_SOUND_PAD":
#if defined(_WIN32)
                "UNAVAILABLE");
#else
                "UNSUPPORTED_PLATFORM");
#endif
            rows.add(row);
        }
        o.getDynamicObject()->setProperty("entries",juce::var(rows));
        return o;
    }
    // No OS reservation: OBS and ArSonMix may observe the same chord.
    // Persistence failure leaves the previous working mapping untouched.
    juce::String upsert(Mapping m) {
        if(!valid(m)|| (m.scope=="SESSION" && m.sessionId!=activeSession_))
            return "INVALID_HOTKEY_TARGET";
        const auto it=std::find_if(entries_.begin(),entries_.end(),
            [&m](const Mapping& item){return item.id==m.id;});
        const bool newSessionRow=m.scope=="SESSION"&&(it==entries_.end()||
            it->scope!=m.scope||it->sessionId!=m.sessionId);
        if((it==entries_.end()&&entries_.size()>=256)||
           (newSessionRow&&std::count_if(entries_.begin(),entries_.end(),[&m](const Mapping& row){
               return row.scope=="SESSION"&&row.sessionId==m.sessionId;
           })>=128))return "HOTKEY_LIMIT_REACHED";
        for(const auto& old:entries_) {
            if(old.id!=m.id && (active(old)||m.operation=="TRIGGER_SOUND_PAD") &&
               sameChord(old,m)&&!canShareChord(old,m))return "HOTKEY_ALREADY_MAPPED";
        }
#if !defined(_WIN32)
        return "HOTKEY_PLATFORM_UNSUPPORTED";
#else
        auto next=entries_;
        if(it==entries_.end())next.push_back(m);
        else next[static_cast<std::size_t>(it-entries_.begin())]=m;
        if(!save(next))return "HOTKEY_PERSISTENCE_FAILED";
        entries_=std::move(next);
        rebuildActive();
#endif
        return {};
    }
    juce::String remove(const juce::String& id) {
        auto next=entries_;
        auto it=std::find_if(next.begin(),next.end(),
            [&id](const Mapping& m){return m.id==id;});
        if(it==next.end()||!active(*it))return "UNKNOWN_HOTKEY_MAPPING";
        next.erase(it);
        if(!save(next))return "HOTKEY_PERSISTENCE_FAILED";
        entries_=std::move(next);
        rebuildActive();
        return {};
    }
    bool attached() const noexcept {
#if defined(_WIN32)
        return window_!=nullptr;
#else
        return false;
#endif
    }
    void attach(void* nativeWindow) {
#if defined(_WIN32)
        auto* newWindow=static_cast<HWND>(nativeWindow);
        if(newWindow==window_)return;
        window_=newWindow&&::IsWindow(newWindow)?newWindow:nullptr;
        capturing_=false; // capture never survives replacement of its peer
        rebuildActive();
#else
        (void)nativeWindow;
#endif
    }
    void detach() {
#if defined(_WIN32)
        window_=nullptr;
#endif
        capturing_=false;
        rebuildActive();
    }
    bool hasActiveBindings() const noexcept {return !registrations_.empty();}
    bool ownsChord(unsigned vk,unsigned modifiers) const noexcept {
        return std::any_of(registrations_.begin(),registrations_.end(),[&](const Registration& entry) {
            const auto& mapping=entries_[entry.index];
            return static_cast<unsigned>(mapping.vk)==vk&&static_cast<unsigned>(mapping.modifiers)==modifiers;
        });
    }
    // The only Windows keyboard API used is read-only high-bit state.
    // Low-bit "recently pressed" is shared/unreliable between applications.
    void poll() {
#if defined(_WIN32)
        if(!hasActiveBindings())return;
        const auto pressed=[](int vk){return (::GetAsyncKeyState(vk)&0x8000)!=0;};
        const int modifiers=(pressed(VK_MENU)?1:0)|(pressed(VK_CONTROL)?2:0)|
            (pressed(VK_SHIFT)?4:0)|((pressed(VK_LWIN)||pressed(VK_RWIN))?8:0);
        pollKeys(modifiers,pressed);
#endif
    }
    // Injectable state reader for deterministic native tests. Each distinct
    // mapped VK is read once per tick; no allocation on idle polls.
    template<class ReadKey>
    void pollKeys(int modifiers,ReadKey&& readKey) {
        if(polling_||registrations_.empty())return;
        struct Guard {bool& flag;~Guard(){flag=false;}} guard{polling_};
        polling_=true;
        std::array<std::int8_t,256> sampled{};
        sampled.fill(-1);
        std::array<std::size_t,256> fired{};
        std::size_t count=0;
        const auto generation=generation_;
        for(auto& reg:registrations_) {
            const auto& m=entries_[reg.index];
            auto& down=sampled[static_cast<std::size_t>(m.vk)];
            if(down<0)down=readKey(m.vk)?1:0;
            if(reg.edge.observe(down!=0,modifiers==m.modifiers))
                fired[count++]=reg.index;
        }
        std::array<bool,256> consumed{};
        for(std::size_t i=0;i<count&&generation==generation_;++i) {
            if(consumed[i])continue;
            // One CONTROL dispatch for each physical edge. Copy only fired
            // rows: nested modal loops/session changes cannot invalidate them.
            const auto mapping=entries_[fired[i]];
            std::vector<Mapping> group;
            for(std::size_t j=i+1;j<count;++j) {
                const auto& other=entries_[fired[j]];
                if(!sameChord(mapping,other))continue;
                if(group.empty())group.push_back(mapping);
                group.push_back(other);consumed[j]=true;
            }
            if(group.empty()) {
                if(handler_)handler_(mapping);
            } else if(groupHandler_)groupHandler_(group);
        }
    }
private:
    struct Registration {std::size_t index;PressEdge edge;};
    bool active(const Mapping& m) const {
        return m.scope=="APP" ||
               (m.scope=="SESSION" && m.sessionId==activeSession_);
    }
    // A global emergency chord can collide with an inactive session when
    // that session is opened/imported. Keep both durable mappings, but give
    // PANIC exclusive precedence inside this app. No OS reservation.
    bool shadowedByPanic(const Mapping& m) const {
        return m.scope=="SESSION" && std::any_of(entries_.begin(),entries_.end(),
            [&m](const Mapping& other){return other.scope=="APP" &&
                other.operation=="PANIC_MUTE" && other.vk==m.vk &&
                other.modifiers==m.modifiers;});
    }
    bool shadowedBySoundPad(const Mapping& m) const {
        return m.scope=="SESSION" && std::any_of(entries_.begin(),entries_.end(),
            [&m](const Mapping& other){return other.operation=="TRIGGER_SOUND_PAD" &&
                other.vk==m.vk && other.modifiers==m.modifiers;});
    }
    bool registered(const juce::String& id) const {
        return std::any_of(registrations_.begin(),registrations_.end(),
            [this,&id](const Registration& reg){return entries_[reg.index].id==id;});
    }
    void rebuildActive() {
        ++generation_;
        registrations_.clear();
        if(!attached()||capturing_)return;
        for(std::size_t i=0;i<entries_.size();++i)
            if(active(entries_[i])&&!shadowedByPanic(entries_[i])&&!shadowedBySoundPad(entries_[i]))
            registrations_.push_back({i,{}});
    }
    bool save(const std::vector<Mapping>& entries) const {
        auto o=juce::var(new juce::DynamicObject());
        o.getDynamicObject()->setProperty("schema","arsonmix.hotkey-registry.v1");
        auto rows=encodeRows(entries);
        o.getDynamicObject()->setProperty("entries",juce::var(rows.primary));
        if(!rows.shared.isEmpty())
            o.getDynamicObject()->setProperty("sharedFxMappings",juce::var(rows.shared));
        if(file_.getParentDirectory().createDirectory().failed())return false;
        juce::TemporaryFile tmp(file_);
        return tmp.getFile().replaceWithText(juce::JSON::toString(o,false)) &&
               tmp.overwriteTargetFileWithTemporary();
    }
    void load() {
        if(!file_.existsAsFile())return;
        const auto content=file_.loadFileAsString();
        if(content.getNumBytesAsUTF8()>128*1024)return;
        const auto doc=juce::JSON::parse(content);
        if(doc.getProperty("schema","").toString()!="arsonmix.hotkey-registry.v1")return;
        std::vector<Mapping> read;
        if(!decodeRows(doc.getProperty("entries",{}),doc.getProperty("sharedFxMappings",{}),
                       256,read))return;
        entries_=std::move(read);
    }
#if defined(_WIN32)
    HWND window_=nullptr;
#endif
    juce::File file_;
    juce::String activeSession_;
    std::vector<Mapping> entries_;
    std::vector<Registration> registrations_;
    std::function<void(const Mapping&)> handler_;
    std::function<void(std::span<const Mapping>)> groupHandler_;
    std::uint64_t generation_=0;
    bool capturing_=false,polling_=false;
};
} // namespace armix::hotkey
