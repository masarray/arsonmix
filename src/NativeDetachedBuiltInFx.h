// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "BuiltInFxAcceptedSnapshot.h"
#include "BuiltInFxUserPresetStore.h"
#include "NativeBuiltInFxBypassOverlay.h"
#if defined(ARMIX_NATIVE_LIMITER_EDITOR)
#include "NativeLimiterWebControl.h"
#endif
#if defined(ARMIX_NATIVE_KEYCONTROL_EDITOR)
#include "../engine/builtin_fx/KeyControlProcessor.h"
#endif

namespace armix::ui::detached_fx {
// Owns no graph, device, DSP or disk worker. The ConsoleWindow supplies the
// unpublished processor and the identity-fenced logical workspace callbacks.
struct Context {
    struct Source {std::uint64_t id;juce::String label;};
    std::function<bool()> current,mayEdit;
    std::function<BuiltInFxBypass()> bypass;
    std::function<void()> toggle;
    std::function<std::vector<Source>()> musicSources;
    juce::String label;
};
inline bool supports(const juce::String& catalog){
    return catalog==builtin_fx::ChannelHarmonyProcessor::catalogIdentity||
           catalog==builtin_fx::AntiNoizProcessor::catalogIdentity||
           catalog=="armix.builtin.key-control.v1"||
           catalog=="armix.builtin.limiter.v1"||
           builtin_fx::EnhancerProcessor::matchesCatalog(catalog);
}
template<class Entry,class P>
auto list(storage::BuiltInFxUserPresetStore& store,const Context& ctx){
    return [&store,ctx]{
        std::vector<Entry> out;
        if(ctx.current())for(const auto& item:store.enumerate(P::catalogIdentity))
            out.push_back({item.id,item.name});
        return out;
    };
}
template<class P>
auto save(storage::BuiltInFxUserPresetStore& store,P& p,const Context& ctx){
    return [&store,&p,ctx](const juce::String& name){
        if(!ctx.mayEdit()||!p.stateSnapshotQuiescent())return false;
        storage::BuiltInFxUserPreset item;
        item.catalogId=P::catalogIdentity;item.name=name;item.category="My Presets";
        item.settings=storage::BuiltInFxAcceptedSnapshot::acceptedSettings(&p,P::catalogIdentity);
        return store.saveNew(item).isEmpty();
    };
}
template<class P,class Parser>
auto load(storage::BuiltInFxUserPresetStore& store,const Context& ctx,Parser parse){
    return [&store,ctx,parse](const juce::String& id)->decltype(parse(juce::var{})){
        storage::BuiltInFxUserPreset item;
        if(!ctx.mayEdit()||store.read(P::catalogIdentity,id,item).isNotEmpty())return {};
        return parse(item.settings);
    };
}

inline bool bind(juce::AudioProcessorEditor& editor,juce::AudioProcessor& processor,
                 storage::BuiltInFxUserPresetStore& store,const Context& ctx,
                 std::uint64_t& sequence){
    // Deliberately called only from logical editor creation; none of these
    // callbacks may consume a mailbox owned by a published audio callback.
#if defined(ARMIX_NATIVE_LEGACY_HARMONY_EDITOR)
    if(auto* face=dynamic_cast<builtin_fx::LegacyHarmonyNativeEditor*>(&editor)){
        using P=builtin_fx::ChannelHarmonyProcessor;
        using Face=builtin_fx::LegacyHarmonyNativeEditor;
        using S=harmony::Settings;
        auto& p=static_cast<P&>(processor);
        const auto sources=[ctx]{
            std::vector<Face::Source> out;
            if(ctx.current()&&ctx.musicSources)
                for(const auto& s:ctx.musicSources())out.push_back({s.id,s.label});
            return out;
        };
        const auto parse=[](const juce::var& v)->std::optional<S>{
            S s;
            s.key=int(v.getProperty("key",0));s.scale=int(v.getProperty("scale",0));
            s.voices=int(v.getProperty("voices",3));s.voiceMode=int(v.getProperty("voiceMode",0));
            s.correction=bool(v.getProperty("correction",false));
            s.wet=float(v.getProperty("wet",.45));s.space=float(v.getProperty("space",.6));
            s.color=float(v.getProperty("color",.5));s.gainDb=float(v.getProperty("gainDb",0.));
            return harmony::valid(s)?std::optional<S>{s}:std::nullopt;
        };
        face->bindHost({ctx.label,ctx.current,ctx.mayEdit,
            [&p,&sequence,ctx,sources](S next){
                if(!ctx.mayEdit()||!p.stateSnapshotQuiescent())return false;
                const auto current=p.acceptedSettings();
                if(next.guideMode==1&&(current.guideMode!=1||current.guideChannelId!=next.guideChannelId)){
                    const auto valid=sources();
                    if(std::none_of(valid.begin(),valid.end(),[&](const auto& x){return x.id==next.guideChannelId;}))return false;
                }
                const auto id=++sequence;
                if(!p.queueAccepted(next,id))return false;
                p.consumeRealtimeEdits();
                P::Completion ack{};
                return p.pollCompletion(ack)&&ack.requestId==id&&ack.applied;
            },ctx.bypass,ctx.toggle,sources,list<Face::Preset,P>(store,ctx),load<P>(store,ctx,parse),
            [&p,&store,ctx](int op,juce::String& id,const juce::String& name)->juce::String{
                if(!ctx.mayEdit()||!p.stateSnapshotQuiescent())return "Harmonice unavailable";
                if(op==2)return store.rename(P::catalogIdentity,id,name);
                if(op==3)return store.remove(P::catalogIdentity,id);
                storage::BuiltInFxUserPreset item;
                if(op==1){
                    if(const auto e=store.read(P::catalogIdentity,id,item);e.isNotEmpty())return e;
                }else if(op==0){
                    item.catalogId=P::catalogIdentity;item.name=name;item.category="My Presets";
                }else return "Invalid preset action";
                // Portable presets deliberately exclude the workspace channel ID.
                item.settings=storage::BuiltInFxAcceptedSnapshot::acceptedSettings(&p,P::catalogIdentity);
                if(op==1)return store.overwrite(item);
                const auto error=store.saveNew(item);
                if(error.isEmpty())id=item.id;
                return error;
            },true});
        return true;
    }
#endif
#if defined(ARMIX_NATIVE_KEYCONTROL_EDITOR)
    if(auto* face=dynamic_cast<builtin_fx::KeyControlNativeEditor*>(&editor)){
        using P=builtin_fx::KeyControlProcessor;
        auto& p=static_cast<P&>(processor);
        face->bindHost({ctx.current,ctx.mayEdit,[&p,&sequence,ctx](int value,std::uint64_t base){
            if(!ctx.mayEdit()||p.acceptedRevision()!=base||!p.stateSnapshotQuiescent())return false;
            const auto id=++sequence;
            if(!p.queueKey(value,id))return false;
            p.consumeRealtimeEdits();
            P::Completion ack{};
            return p.pollCompletion(ack)&&ack.requestId==id&&ack.semitones==value&&ack.applied;
        },ctx.bypass,ctx.toggle});
        return true;
    }
#endif
#if defined(ARMIX_NATIVE_ANTI_NOIZ_EDITOR)
    if(auto* face=dynamic_cast<builtin_fx::AntiNoizNativeEditor*>(&editor)){
        using P=builtin_fx::AntiNoizProcessor;
        using Face=builtin_fx::AntiNoizNativeEditor;
        using S=P::Core::Settings;
        using K=P::Control::Kind;
        auto& p=static_cast<P&>(processor);
        const auto parse=[](const juce::var& v)->std::optional<S>{
            S s;return builtin_fx::AntiNoizPortableSettings::parseSettings(v,s)?std::optional<S>{s}:std::nullopt;
        };
        face->bindHost({ctx.current,ctx.mayEdit,ctx.bypass,ctx.toggle,
            [&p,&sequence,ctx](K kind,S settings,std::function<void(bool)> completion){
                // No microphone or PCM here; Learn and noise audition stay
                // unavailable even if an old session contains a profile.
                if(kind!=K::settings||!ctx.mayEdit()||!p.stateSnapshotQuiescent())return false;
                const auto id=++sequence;
                if(!p.queueSettings(settings,id))return false;
                p.consumeRealtimeEdits();
                P::Control::Completion ack{};
                const bool ok=p.pollCompletion(ack)&&ack.id==id&&ack.applied;
                // UI completion runs after send() returns, as in live mode.
                if(completion)juce::MessageManager::callAsync([fn=std::move(completion),ok]{fn(ok);});
                return true;
            },list<Face::Preset,P>(store,ctx),load<P>(store,ctx,parse),save(store,p,ctx)});
        return true;
    }
#endif
#if defined(ARMIX_NATIVE_ENHANCER_EDITOR)
    if(auto* face=dynamic_cast<builtin_fx::EnhancerEditorBinding*>(&editor)){
        using P=builtin_fx::EnhancerProcessor;
        auto& p=static_cast<P&>(processor);
        face->bindHost({ctx.mayEdit,[&p,ctx](builtin_fx::enhancer::Parameters next,std::uint64_t base,
                 builtin_fx::EnhancerNativeEditor::Reply completion){
            if(!ctx.mayEdit()||p.revision()!=base||!p.stateSnapshotQuiescent())return false;
            const auto epoch=p.epoch();
            if(!p.queue({epoch,base+1,next}))return false;
            p.consumeRealtimeEdits();
            builtin_fx::enhancer::Control::Ack ack{};
            const bool ok=p.pollAck(ack)&&ack.epoch==epoch&&ack.revision==base+1&&ack.applied;
            if(completion)completion(ok);
            return true;
        },ctx.bypass,ctx.toggle,true});
        return true;
    }
#endif
#if defined(ARMIX_NATIVE_LIMITER_EDITOR)
    if(auto* face=dynamic_cast<builtin_fx::LimiterNativeEditor*>(&editor)){
        using P=builtin_fx::LimiterProcessor;
        using Face=builtin_fx::LimiterNativeEditor;
        auto& p=static_cast<P&>(processor);
        // LimiterProcessor::submit already has an unpublished direct-apply
        // path; omit the live shared analysis bus in this detached window.
        face->bindHost({ctx.current,ctx.mayEdit,ctx.bypass,ctx.toggle,ctx.label,{},
            list<Face::UserPreset,P>(store,ctx),save(store,p,ctx),
            load<P>(store,ctx,builtin_fx::NativeLimiterWebControl::parse)});
        return true;
    }
#endif
    return false;
}
}
