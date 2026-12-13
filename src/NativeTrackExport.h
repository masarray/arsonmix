// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeFxRackArchive.h"
#include <cmath>

namespace armix::storage {
// An inspectable single-channel export; not an audio render or a route preset.
class NativeTrackExport final {
public:
    static juce::var manifest(const juce::var& snapshot,const juce::String& channelId){
        if(channelId.isEmpty())return {};
        const auto rows=snapshot.getProperty("graph",{}).getProperty("channels",{});
        if(!rows.isArray())return {};
        for(const auto& row:*rows.getArray()){
            if(row.getProperty("id",{}).toString()!=channelId)continue;
            const auto role=row.getProperty("role",{}).toString();
            if(role!="INPUT"&&role!="GROUP"&&role!="FX_RETURN")return {};
            auto track=std::make_unique<juce::DynamicObject>();
            track->setProperty("name",row.getProperty("name",{}).toString().substring(0,128));
            track->setProperty("role",role);
            const auto width=row.getProperty("processingFormat",{}).toString();
            if(width!="MONO"&&width!="STEREO")return {};
            track->setProperty("processingFormat",width);
            const auto accepted=row.getProperty("controls",{});
            auto controls=std::make_unique<juce::DynamicObject>();
            for(const auto* key:{"faderDb","pan","inputGainDb","wireSumGainDb"}){
                const auto v=accepted.getProperty(key,{});
                if((v.isDouble()||v.isInt()||v.isInt64())&&std::isfinite(double(v)))controls->setProperty(key,v);
            }
            for(const auto* key:{"mute","polarityInverted"}){
                const auto v=accepted.getProperty(key,{});
                if(v.isBool())controls->setProperty(key,v);
            }
            if(!controls->hasProperty("faderDb")||!controls->hasProperty("pan")||!controls->hasProperty("mute"))
                return {};
            track->setProperty("controls",juce::var(controls.release()));
            const auto entries=snapshot.getProperty("channelAppearance",{}).getProperty("entries",{});
            if(const auto* list=entries.getArray())for(const auto& entry:*list){
                if(entry.getProperty("id",{}).toString()!=channelId)continue;
                const auto name=entry.getProperty("name",{}).toString();
                if(name.isNotEmpty())track->setProperty("name",name.substring(0,128));
                for(const auto* key:{"color","icon","instrumentIcon"}){
                    const auto value=entry.getProperty(key,{});
                    if(value.isString())track->setProperty(key,value.toString().substring(0,64));
                }
                break;
            }
            auto root=std::make_unique<juce::DynamicObject>();
            root->setProperty("schema","arsonmix.track-export.v1");
            root->setProperty("track",juce::var(track.release()));
            root->setProperty("fxRack","rack.arfx");
            root->setProperty("scope","Track settings and FX state. No audio, device assignments, routing, MIDI or hotkeys.");
            return juce::var(root.release());
        }
        return {};
    }
    static juce::String save(const juce::File& file,const juce::var& manifest,const FxRackFile& rack){
        if(!file.hasFileExtension("zip"))return "Use .zip file extension";
        if(!manifest.isObject()||rack.single)return "Invalid track export";
        juce::MemoryBlock rackBytes;
        if(const auto error=NativeFxRackArchive::encode(rack,rackBytes);error.isNotEmpty())return error;
        const auto metadata=juce::JSON::toString(manifest);
        juce::TemporaryFile tmp(file);
        auto out=tmp.getFile().createOutputStream();
        if(!out||!out->openedOk())return "Cannot create track package";
        juce::ZipFile::Builder zip;
        const auto now=juce::Time::getCurrentTime();
        zip.addEntry(std::make_unique<juce::MemoryInputStream>(metadata.toRawUTF8(),metadata.getNumBytesAsUTF8(),false),
            3,"track.json",now);
        zip.addEntry(std::make_unique<juce::MemoryInputStream>(rackBytes.getData(),rackBytes.getSize(),false),
            0,"rack.arfx",now);
        if(!zip.writeToStream(*out,nullptr))return "Cannot write track package";
        out->flush();
        if(out->getStatus().failed())return "Cannot flush track package";
        out.reset();
        return tmp.overwriteTargetFileWithTemporary()?juce::String{}:juce::String("Cannot commit track package");
    }
};
}
