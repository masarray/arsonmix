// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeFxRackArchive.h"
#include "NativeChannelAppearanceStore.h"
#include <cmath>
#include <optional>

namespace armix::storage {
// An inspectable single-channel export; not an audio render or a route preset.
class NativeTrackExport final {
    static constexpr int metadataLimit=32*1024;
    static constexpr int rackLimit=72*1024*1024;
    static bool readEntry(juce::ZipFile& zip,int i,int limit,juce::MemoryBlock& bytes){
        const auto* entry=zip.getEntry(i);
        if(!entry||entry->uncompressedSize<=0||entry->uncompressedSize>limit)return false;
        std::unique_ptr<juce::InputStream> input(zip.createStreamForEntry(i));
        if(!input)return false;
        input->readIntoMemoryBlock(bytes,static_cast<int>(entry->uncompressedSize)+1);
        return bytes.getSize()==static_cast<std::size_t>(entry->uncompressedSize);
    }
    // Auto Ducker's opaque ARFX state is the one built-in rack state that
    // carries Show-local sidechain ChannelIds. Preserve its eight DSP values,
    // but do not send those IDs to another Show or accidentally bind a same ID.
    static bool removeShowLocalKeys(FxRackFile& rack){
        for(auto& fx:rack.effects){
            if(fx.catalogId!="armix.builtin.auto-ducker.v1")continue;
            const auto bytes=fx.binary.getSize();
            if(bytes<44)return false;
            juce::MemoryInputStream in(fx.binary,false);
            if(in.readInt()!=0x41445543)return false;
            const auto version=in.readInt();
            if(version==1){if(bytes!=48)return false;in.readInt64();}
            else if(version==2){
                const auto count=in.readInt();
                if(count<0||count>64||bytes!=44+static_cast<std::size_t>(count)*8)return false;
                for(int i=0;i<count;++i)in.readInt64();
            }else return false;
            char dynamics[32];
            if(in.read(dynamics,sizeof dynamics)!=sizeof dynamics||!in.isExhausted())return false;
            juce::MemoryOutputStream out;
            if(!out.writeInt(0x41445543)||!out.writeInt(2)||!out.writeInt(0)||
               !out.write(dynamics,sizeof dynamics))return false;
            fx.binary=out.getMemoryBlock();
        }
        return true;
    }
public:
    struct Contents {
        juce::String name,role,format,color,icon;
        float fader=1.f,pan=0.f;
        bool mute=false;
        std::optional<float> inputGain,wireSumGain;
        std::optional<bool> polarity;
        FxRackFile rack;
    };
    static bool decodeManifest(const juce::var& root,Contents& result){
        if(!root.isObject()||root.getProperty("schema",{})!=juce::var("arsonmix.track-export.v1")||
           root.getProperty("fxRack",{})!=juce::var("rack.arfx"))return false;
        const auto track=root.getProperty("track",{});
        const auto c=track.getProperty("controls",{});
        Contents parsed;
        const auto n=track.getProperty("name",{});
        parsed.name=n.toString();
        parsed.role=track.getProperty("role",{}).toString();
        parsed.format=track.getProperty("processingFormat",{}).toString();
        if(!track.isObject()||!c.isObject()||!n.isString()||parsed.name.isEmpty()||
           parsed.name.length()>128||
           (parsed.role!="INPUT"&&parsed.role!="GROUP"&&parsed.role!="FX_RETURN")||
           (parsed.format!="MONO"&&parsed.format!="STEREO"))return false;
        using Appearance=armix::appearance::Store;
        const auto color=track.getProperty("color",{}),icon=track.getProperty("icon",{}),
                   instrument=track.getProperty("instrumentIcon",{});
        if(!color.isVoid()&&(!color.isString()||!Appearance::validColor(color.toString())))return false;
        if(!icon.isVoid()&&(!icon.isString()||!Appearance::validIcon(icon.toString())))return false;
        if(!instrument.isVoid()&&(!instrument.isString()||!Appearance::isInstrument(instrument.toString())))return false;
        parsed.color=color.toString();
        parsed.icon=instrument.isVoid()?icon.toString():instrument.toString();
        const auto number=[](const juce::var& v,double min,double max)->std::optional<double>{
            if(!v.isDouble()&&!v.isInt()&&!v.isInt64())return {};
            const auto x=double(v);
            if(!std::isfinite(x)||x<min||x>max)return {};
            return x;
        };
        const auto gain=[&](const char* linear,const char* db,double minDb,double maxDb,double maxGain)
                ->std::optional<float>{
            const auto raw=c.getProperty(linear,{});
            if(!raw.isVoid()){
                if(const auto valid=number(raw,0.,maxGain))return static_cast<float>(*valid);
                return {};
            }
            if(const auto legacy=number(c.getProperty(db,{}),minDb,maxDb))
                return static_cast<float>(*legacy==minDb?0.:std::min(maxGain,std::pow(10.,*legacy/20.)));
            return {};
        };
        const auto fader=gain("faderLinear","faderDb",-60.,12.,4.);
        const auto pan=number(c.getProperty("pan",{}),-1.,1.);
        const auto mute=c.getProperty("mute",{}),polarity=c.getProperty("polarityInverted",{});
        if(!fader||!pan||!mute.isBool()||(!polarity.isVoid()&&(!polarity.isBool()||parsed.role!="INPUT")))return false;
        parsed.fader=*fader;parsed.pan=static_cast<float>(*pan);parsed.mute=bool(mute);
        if(!polarity.isVoid())parsed.polarity=bool(polarity);
        if(c.hasProperty("inputGainLinear")||c.hasProperty("inputGainDb")){
            parsed.inputGain=gain("inputGainLinear","inputGainDb",-144.,24.083,16.);
            if(!parsed.inputGain||parsed.role!="INPUT")return false;
        }
        if(c.hasProperty("wireSumGainLinear")||c.hasProperty("wireSumGainDb")){
            parsed.wireSumGain=gain("wireSumGainLinear","wireSumGainDb",-60.,6.021,2.);
            if(!parsed.wireSumGain)return false;
        }
        result=std::move(parsed);return true;
    }
    static juce::String load(const juce::File& file,Contents& result){
        if(!file.hasFileExtension("zip")||!file.existsAsFile()||file.getSize()<=0||
           file.getSize()>rackLimit+metadataLimit+4096)return "Invalid track package size";
        auto input=file.createInputStream();
        if(!input||!input->openedOk())return "Cannot read track package";
        juce::ZipFile zip(*input);
        if(zip.getNumEntries()!=2)return "Expected track.json and rack.arfx";
        const auto metadata=zip.getIndexOfFileName("track.json",false);
        const auto fx=zip.getIndexOfFileName("rack.arfx",false);
        juce::MemoryBlock json;
        if(metadata<0||fx<0||!readEntry(zip,metadata,metadataLimit,json))return "Invalid track metadata";
        const auto size=json.getSize();
        const auto* utf8=static_cast<const char*>(json.getData());
        if(std::memchr(utf8,0,size))return "Invalid track metadata encoding";
        const auto decoded=juce::String::fromUTF8(utf8,static_cast<int>(size));
        if(decoded.getNumBytesAsUTF8()!=size||std::memcmp(utf8,decoded.toRawUTF8(),size)!=0)
            return "Invalid track metadata encoding";
        Contents candidate;
        if(!decodeManifest(juce::JSON::parse(decoded),candidate))return "Invalid track settings";
        juce::MemoryBlock rackBytes;
        if(!readEntry(zip,fx,rackLimit,rackBytes))return "Invalid track rack";
        if(const auto error=NativeFxRackArchive::decode(rackBytes,candidate.rack);error.isNotEmpty())return error;
        if(candidate.rack.single)return "Expected a full FX rack";
        if(!removeShowLocalKeys(candidate.rack))return "Invalid Auto Ducker state";
        result=std::move(candidate);return {};
    }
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
            for(const auto* key:{"faderDb","pan","inputGainDb","wireSumGainDb","faderLinear","inputGainLinear","wireSumGainLinear"}){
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
        Contents validation;
        if(!decodeManifest(manifest,validation)||rack.single)return "Invalid track export";
        juce::MemoryBlock rackBytes;
        const FxRackFile* portable=&rack;
        std::optional<FxRackFile> withLocalKeysRemoved;
        if(std::any_of(rack.effects.begin(),rack.effects.end(),[](const auto& fx){
            return fx.catalogId=="armix.builtin.auto-ducker.v1";
        })){
            withLocalKeysRemoved=rack;
            if(!removeShowLocalKeys(*withLocalKeysRemoved))return "Invalid Auto Ducker state";
            portable=&*withLocalKeysRemoved;
        }
        if(const auto error=NativeFxRackArchive::encode(*portable,rackBytes);error.isNotEmpty())return error;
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
