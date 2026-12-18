// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_core/juce_core.h>
#include "../engine/soundpad/PreparedSoundPad.h"
#include <array>
#include <memory>
#include <cmath>
#include <utility>

namespace armix::soundpad {
// Metadata only. No PCM, driver/output authorization, active voice or
// filesystem reads in the codec. Local journal and .smix use one validator.
struct BankPad {
    juce::File file;
    juce::String label,icon="wave",color;
    float gain=.25f;
    bool loop=false;
    PlaybackStyle style=PlaybackStyle::replay;
};
struct BankCodec final {
    static constexpr auto padCount=PreparedSoundPad::pads;
    static constexpr juce::int64 maxBytes=512*1024;
    using Bank=std::array<BankPad,padCount>;
    // Old journals had no owner; retain their compatibility. A tagged
    // journal from another session is not newer state of this checkpoint.
    static bool preferCheckpoint(bool localValid,const juce::String& localOwner,
                                 const juce::String& sessionId) noexcept {
        return !localValid||(!localOwner.isEmpty()&&localOwner!=sessionId);
    }
    static bool validIcon(const juce::String& s){
        static constexpr const char* icons[]={"wave","laugh","clap","horn","bell","star","heart","drum","music","music-2","mic","headphones","speaker","volume-2","radio","guitar","piano","disc-3","party-popper","sparkles","zap","flame","bomb","siren","trophy","smile","ghost","dog","cloud-lightning","timer","circle-alert","car"};
        for(const auto* icon:icons)if(s==icon)return true;
        return false;
    }
    static bool validColor(const juce::String& s){
        if(s.isEmpty())return true;
        if(s.length()!=7||s[0]!='#')return false;
        for(int i=1;i<7;++i)if(juce::CharacterFunctions::getHexDigitValue(s[i])<0)return false;
        return true;
    }
    static bool decode(const juce::var& value,Bank& out){
        if(!value.isObject()||value.getProperty("schema","").toString()!="arsonmix.soundpad.v1")return false;
        const auto rows=value.getProperty("pads",{});const auto* a=rows.getArray();
        if(!a||(a->size()!=8&&a->size()!=16&&a->size()!=static_cast<int>(padCount)))return false;
        Bank next{};
        for(int i=0;i<a->size();++i){
            const auto& row=(*a)[i];if(!row.isObject())return false;
            const auto rawPath=row.getProperty("file",""),rawLabel=row.getProperty("label","");
            const auto rawIcon=row.getProperty("icon",""),rawColor=row.getProperty("color","");
            const auto rawGain=row.getProperty("gain",.25),loop=row.getProperty("loop",false);
            const auto mode=row.getProperty("playbackStyle",int(PlaybackStyle::replay));
            if(!rawPath.isString()||!rawLabel.isString()||!rawIcon.isString()||!rawColor.isString()||
               !(rawGain.isDouble()||rawGain.isInt()||rawGain.isInt64())||!loop.isBool()||!mode.isInt()||!validPlaybackStyle(int(mode)))return false;
            const auto path=rawPath.toString(),label=rawLabel.toString(),icon=rawIcon.toString(),color=rawColor.toString().toLowerCase();
            const auto gain=static_cast<double>(rawGain);
            if(path.length()>4096||(!path.isEmpty()&&!juce::File::isAbsolutePath(path))||
               label.length()>64||!validIcon(icon)||!validColor(color)||!std::isfinite(gain)||gain<0.||gain>maxPadGain)return false;
            next[static_cast<std::size_t>(i)]={path.isEmpty()?juce::File{}:juce::File(path),label,icon,color,static_cast<float>(gain),bool(loop),PlaybackStyle(int(mode))};
        }
        out=std::move(next);return true;
    }
    static juce::var encode(const Bank& bank){
        auto root=std::make_unique<juce::DynamicObject>();root->setProperty("schema","arsonmix.soundpad.v1");
        juce::Array<juce::var> rows;
        for(const auto& p:bank){
            auto row=std::make_unique<juce::DynamicObject>();
            row->setProperty("file",p.file.getFullPathName());row->setProperty("label",p.label);
            row->setProperty("icon",p.icon);row->setProperty("color",p.color);
            row->setProperty("gain",static_cast<double>(p.gain));row->setProperty("loop",p.loop);
            row->setProperty("playbackStyle",int(p.style));
            rows.add(juce::var(row.release()));
        }
        root->setProperty("pads",juce::var(rows));return juce::var(root.release());
    }
};
} // namespace armix::soundpad
