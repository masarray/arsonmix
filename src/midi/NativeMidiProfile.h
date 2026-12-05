// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "NativeMidiIo.h"
// Machine-local reusable surface templates. Only explicit bank slots are
// portable across sessions; never replace a fixed ChannelId with an ordinal.
namespace armix::midi {
struct ProfileJob {
    enum class Kind { list, save, load };
    Kind kind=Kind::list;juce::File home;juce::String name;std::vector<Mapping> rows;
};
struct ProfileReply {
    ProfileJob::Kind kind=ProfileJob::Kind::list;bool ok=false;
    std::vector<juce::String> names;std::vector<Mapping> rows;
};
class ProfileStore {
    static constexpr size_t maxProfiles=32,maxRows=128;
    static constexpr int64_t maxBytes=128*1024;
    using Library=std::map<juce::String,std::vector<Mapping>>;
    static bool validRows(const std::vector<Mapping>& rows){
        if(rows.empty()||rows.size()>maxRows)return false;
        Registry check;uint64_t id=0;
        for(auto row:rows){
            if(!surfaceRelative(row.target))return false;
            row.id=++id;row.source.binding=1;row.target.session=1;
            if(check.upsert(row)!=Edit::ok)return false;
        }
        return true;
    }
    static juce::var encode(const Library& library){
        auto root=object();put(root,"schema","arsonmix.midi-surface-profiles.v1");
        juce::Array<juce::var> profiles;
        for(const auto& [name,rows]:library){
            auto profile=object();put(profile,"name",name);juce::Array<juce::var> values;
            for(const auto& m:rows){
                auto x=object();put(x,"channel",int(m.source.channel));put(x,"family",int(m.source.family));put(x,"number",int(m.source.number));
                put(x,"slot",int(m.target.channel));if(m.target.selected)put(x,"selectedScope",true);if(m.target.focused){put(x,"focusedScope",true);put(x,"paramId",juce::String(m.target.fx.parameter.data()));put(x,"catalogId",juce::String(m.target.fx.catalog.data()));}put(x,"parameter",int(m.target.param));put(x,"mode",int(m.mode));putResponse(x,m.response);values.add(x);
            }
            put(profile,"rows",juce::var(values));profiles.add(profile);
        }
        put(root,"profiles",juce::var(profiles));return root;
    }
    static bool decode(const juce::var& root,Library& out){
        if(root.getProperty("schema",{}).toString()!="arsonmix.midi-surface-profiles.v1")return false;
        const auto profiles=root.getProperty("profiles",{});const auto* all=profiles.getArray();
        if(!all||all->size()>int(maxProfiles))return false;
        Library next;
        for(const auto& profile:*all){
            const auto name=profile.getProperty("name",{}),rows=profile.getProperty("rows",{});
            if(!name.isString()||!validName(name.toString())||!rows.isArray()||rows.getArray()->size()>int(maxRows))return false;
            std::vector<Mapping> values;
            for(const auto& row:*rows.getArray()){
                const auto c=row.getProperty("channel",{}),f=row.getProperty("family",{}),n=row.getProperty("number",{}),s=row.getProperty("slot",{}),p=row.getProperty("parameter",{}),m=row.getProperty("mode",{});
                if(!c.isInt()||!f.isInt()||!n.isInt()||!s.isInt()||!p.isInt()||!m.isInt()||
                   int(c)<0||int(c)>15||int(f)<0||int(f)>int(Family::pitchBend)||int(n)<0||int(n)>127||
                   int(s)<1||int(s)>8||int(p)<0||int(p)>int(Param::fxParameterToggle)||int(m)<0||int(m)>int(Mode::cc14))return false;
                const auto selected=row.getProperty("selectedScope",{}),focused=row.getProperty("focusedScope",{});
                if((!selected.isVoid()&&!selected.isBool())||(!focused.isVoid()&&!focused.isBool()))return false;
                const bool focus=!focused.isVoid()&&bool(focused);
                FxIdentity fx;
                const auto paramId=row.getProperty("paramId",{}),catalogId=row.getProperty("catalogId",{});
                if(focus){
                    if(!paramId.isString()||!catalogId.isString()||!FxIdentity::assign(fx.parameter,paramId.toString().toStdString())||!FxIdentity::assign(fx.catalog,catalogId.toString().toStdString()))return false;
                }else if(!paramId.isVoid()||!catalogId.isVoid())return false;
                const auto response=readResponse(row);if(!response)return false;
                values.push_back({uint64_t(values.size()+1),{1,uint8_t(int(c)),uint8_t(int(n)),static_cast<Family>(int(f))},
                    {1,uint64_t(int(s)),static_cast<Param>(int(p)),0,!focus&&(selected.isVoid()||!bool(selected)),0,0,fx,0,{},!selected.isVoid()&&bool(selected),focus},static_cast<Mode>(int(m)),*response});
            }
            if(!validRows(values)||!next.emplace(name.toString(),std::move(values)).second)return false;
        }
        out=std::move(next);return true;
    }
public:
    static bool validName(const juce::String& name){
        return name.isNotEmpty()&&name.length()<=48&&name==name.trim()&&
            name.containsOnly("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 _-");
    }
    ProfileReply failed(const ProfileJob& j){ProfileReply r;r.kind=j.kind;return r;}
    ProfileReply execute(const ProfileJob& j){
        auto r=failed(j);Library library;
        const auto file=j.home.getChildFile("midi-controller-profiles.v1.json");
        if(file.exists()){
            if(!file.existsAsFile()||file.getSize()<1||file.getSize()>maxBytes||
               !decode(juce::JSON::parse(file.loadFileAsString()),library))return r;
        }
        if(j.kind==ProfileJob::Kind::save){
            if(!validName(j.name)||!validRows(j.rows)||library.size()>=maxProfiles||library.count(j.name))return r;
            library.emplace(j.name,j.rows);
            const auto text=juce::JSON::toString(encode(library),false);
            Library verified;
            if(text.getNumBytesAsUTF8()>maxBytes||!decode(juce::JSON::parse(text),verified)||file.getParentDirectory().createDirectory().failed())return r;
            juce::TemporaryFile tmp(file);
            if(!tmp.getFile().replaceWithText(text)||tmp.getFile().loadFileAsString()!=text||!tmp.overwriteTargetFileWithTemporary())return r;
        }else if(j.kind==ProfileJob::Kind::load){
            const auto it=library.find(j.name);if(it==library.end())return r;r.rows=it->second;
        }
        for(const auto& [name,rows]:library){(void)rows;r.names.push_back(name);}
        r.ok=true;return r;
    }
};
} // namespace armix::midi
