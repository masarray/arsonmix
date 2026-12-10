// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../NativeMixerSessionDocument.h"
#include <map>

namespace armix::lms {
// Only control-side, user-confirmed preferences; no saved audio lease or ordinal.
struct LocalOutputIntent {
    enum class Type { none, direct, wasapi };
    Type type=Type::none;
    juce::String device, identity, port;
    int pin=-1; // physical driver pin or WASAPI side
    bool mute=false;
    bool operator==(const LocalOutputIntent&) const = default;
};
using LocalOutputIntents=std::map<std::string,LocalOutputIntent>;
struct LocalDlmsProfile {
    OfflineSpeakerDraft design;
    LocalOutputIntents outputs;
};
class LocalDlmsProfileStore {
    static constexpr int maxBytes=1024*1024;
    static const juce::String& schema(){static const juce::String key("arsonmix.dlms.local.v1");return key;}
    static bool token(const juce::String& s,int max){return s.isNotEmpty()&&s.length()<=max;}
public:
    static juce::File fileFor(const juce::File& dir,const juce::String& session) {
        if(session.isNotEmpty()&&(session.length()!=36||!session.containsOnly("0123456789abcdef-")))return {};
        return dir.getChildFile("dlms-local-"+(session.isEmpty()?juce::String("initial"):session)+".json");
    }
    static std::optional<LocalDlmsProfile> load(const juce::File& file) {
        if(!file.existsAsFile()||file.getSize()>maxBytes)return {};
        const auto json=juce::JSON::parse(file.loadFileAsString());
        LocalDlmsProfile result;
        if(!json.isObject()||json.getProperty("schema",{}).toString()!=schema()||
           !armix::session::Codec::decodeDlmsDesign(json.getProperty("design",{}),result.design))return {};
        const auto outputs=json.getProperty("outputs",{});
        const auto* list=outputs.getArray();
        if(!list||list->size()>256)return {};
        for(const auto& row:*list){
            const auto id=row.getProperty("id",{}).toString().toStdString();
            const auto type=row.getProperty("type",{}).toString();
            const auto pin=row.getProperty("pin",{});
            const auto mute=row.getProperty("mute",{});
            LocalOutputIntent next;
            next.device=row.getProperty("device",{}).toString();next.identity=row.getProperty("identity",{}).toString();
            next.port=row.getProperty("port",{}).toString();
            if(!row.isObject()||!row.getProperty("device",{}).isString()||
               !row.getProperty("identity",{}).isString()||!row.getProperty("port",{}).isString()||
               !pin.isInt()||!mute.isBool()||
               std::none_of(result.design.outputs.begin(),result.design.outputs.end(),[&](const auto& o){return o.outputId==id;}))return {};
            next.pin=static_cast<int>(pin);next.mute=static_cast<bool>(mute);
            if(type=="none"&&next.pin==-1&&next.device.isEmpty()&&next.identity.isEmpty()&&next.port.isEmpty())next.type=LocalOutputIntent::Type::none;
            else if(type=="direct"&&next.pin>=0&&next.pin<1024&&token(next.device,512)&&token(next.identity,2048)&&token(next.port,512))next.type=LocalOutputIntent::Type::direct;
            else if(type=="wasapi"&&next.pin>=0&&next.pin<2&&token(next.device,512)&&token(next.identity,2048)&&next.port.isEmpty())next.type=LocalOutputIntent::Type::wasapi;
            else return {};
            if(!result.outputs.emplace(id,std::move(next)).second)return {};
        }
        return result;
    }
    static bool save(const juce::File& file,const OfflineSpeakerDraft& design,const LocalOutputIntents& intents){
        if(file==juce::File{})return false;
        const auto draft=armix::session::Codec::encodeDlmsDesign(design);
        if(!draft.isObject())return false;
        juce::Array<juce::var> rows;
        for(const auto& o:design.outputs){
            const auto found=intents.find(o.outputId);
            if(found==intents.end())continue;
            const auto& intent=found->second;
            auto row=std::make_unique<juce::DynamicObject>();
            row->setProperty("id",juce::String::fromUTF8(o.outputId.c_str()));
            row->setProperty("type",intent.type==LocalOutputIntent::Type::direct?"direct":intent.type==LocalOutputIntent::Type::wasapi?"wasapi":"none");
            row->setProperty("device",intent.device);row->setProperty("identity",intent.identity);
            row->setProperty("port",intent.port);row->setProperty("pin",intent.pin);row->setProperty("mute",intent.mute);
            rows.add(juce::var(row.release()));
        }
        auto root=std::make_unique<juce::DynamicObject>();
        root->setProperty("schema",schema());root->setProperty("design",draft);root->setProperty("outputs",juce::var(rows));
        const auto text=juce::JSON::toString(juce::var(root.release()),true,17);
        if(text.getNumBytesAsUTF8()>maxBytes||file.getParentDirectory().createDirectory().failed())return false;
        juce::TemporaryFile tmp(file);
        return tmp.getFile().replaceWithText(text)&&tmp.overwriteTargetFileWithTemporary();
    }
};
}
