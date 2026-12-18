// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeSoundPadBank.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <optional>

namespace armix::soundpad {
// Four Freesound CC0 samples for the native mixer. Keep
// names fixed; this API never downloads or accepts a location from the UI.
struct StarterPack final {
    struct Entry {const char* file;const char* label;const char* icon;const char* color;};
    static constexpr std::array<Entry,4> entries{{
        {"gasp.wav","Kaget","mic","#F3A447"}, {"wah-wah.wav","Wah Wah","horn","#C068F4"},
        {"laugh.wav","Ketawa","laugh","#1EBCD1"}, {"cartoon-punch.wav","Punch","zap","#F1688A"}
    }};
    using Samples=std::array<BankPad,entries.size()>;
    static constexpr int firstPagePads=static_cast<int>(BankCodec::padCount/2);
    static constexpr juce::int64 perFileLimit=1024*1024;
    static bool pristine(const BankPad& p) noexcept{
        return p.file==juce::File{}&&p.label.isEmpty()&&p.icon=="wave"&&p.color.isEmpty()&&
            p.gain==.25f&&!p.loop&&p.style==PlaybackStyle::replay;
    }
    static bool available(const juce::File& folder){
        for(const auto& e:entries){
            const auto f=folder.getChildFile(e.file);
            const auto bytes=f.getSize();
            if(!f.existsAsFile()||bytes<44||bytes>perFileLimit)return false;
        }
        return true;
    }
    // Worker-only; the app-data cache owns these files even if the user
    // later extracts the portable build to a different directory.
    static std::optional<Samples> prepare(const juce::File& source,const juce::File& target){
        if(!available(source)||target.createDirectory().failed())return {};
        Samples out{};
        juce::WavAudioFormat wav;
        for(std::size_t i=0;i<entries.size();++i){
            const auto& e=entries[i];
            const auto from=source.getChildFile(e.file);
            auto data=from.createInputStream();
            if(!data||data->getTotalLength()<44||data->getTotalLength()>perFileLimit)return {};
            std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(data.release(),true));
            if(!reader||reader->sampleRate!=44100.||reader->numChannels!=2||reader->bitsPerSample!=16||
               reader->lengthInSamples<=0||reader->lengthInSamples>44100*6)return {};
            const auto local=target.getChildFile(e.file);
            const juce::TemporaryFile temp(local);
            if(!from.copyFileTo(temp.getFile())||!temp.overwriteTargetFileWithTemporary())return {};
            out[i]={local,e.label,e.icon,e.color,.25f,false,PlaybackStyle::replay};
        }
        return out;
    }
};
} // namespace armix::soundpad