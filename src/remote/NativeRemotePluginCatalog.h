// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "../../engine/remote/RemoteDetailContract.h"
#include <juce_core/juce_core.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <unordered_set>
#include <vector>

namespace armix::remote {
// Host-side inventory adapter. External catalogue keys are local paths; use
// an opaque per-host-process token and resolve only against the current host
// catalogue. Never accept a path or an unlisted/hidden entry from a helper.
class NativeRemotePluginCatalog final {
public:
    static constexpr std::size_t maxRows=512; // current DETAIL pagination: 32 x 16
    struct Entry {
        juce::String wire,host,name,vendor,category;
        bool builtin=false,favorite=false,managed=false;
    };
    struct Inventory {std::vector<Entry> rows;bool scanning=false,truncated=false,available=false;};
    static juce::String wireId(const juce::String& host){
        if(host.isEmpty()||host.getNumBytesAsUTF8()>4096)return {};
        if(!host.containsChar('|')){
            DetailToken<128> valid;
            if(host.startsWith("host-vst3:")||!valid.assign(host.toStdString()))return {};
            return host;
        }
        static const auto salt=[]{
            struct Secret{std::array<unsigned char,32> bytes{};bool good=false;};
            Secret x;x.good=RAND_bytes(x.bytes.data(),int(x.bytes.size()))==1;return x;
        }();
        if(!salt.good)return {};
        const auto bytes=host.toStdString();
        std::array<unsigned char,EVP_MAX_MD_SIZE> digest{};unsigned len=0;
        if(!HMAC(EVP_sha256(),salt.bytes.data(),int(salt.bytes.size()),
                 reinterpret_cast<const unsigned char*>(bytes.data()),bytes.size(),digest.data(),&len)||len!=32)return {};
        static constexpr char hex[]="0123456789abcdef";std::string token="host-vst3:";
        for(unsigned i=0;i<len;++i){token.push_back(hex[digest[i]>>4]);token.push_back(hex[digest[i]&15]);}
        return juce::String(token);
    }
    static juce::String label(juce::String text,const char* fallback,int length=96){
        // Metadata is untrusted; do not expose descriptor paths in labels.
        if(text.containsChar('/')||text.containsChar('\\')||text.contains("file:"))return fallback;
        auto out=text.substring(0,length).replaceCharacters("\r\n\t","   ").trim();
        return out.isEmpty()?juce::String(fallback):out;
    }
    static Inventory read(const juce::var& raw){
        Inventory result;result.available=raw.isObject();if(!result.available)return result;
        result.scanning=raw.getProperty("scanning",{})==juce::var(true);
        std::unordered_set<std::string> ids;
        const auto add=[&](const juce::var& items,bool builtin){
            if(!items.isArray())return;
            for(const auto& item:*items.getArray()){
                if(!item.isObject()||item.getProperty("hidden",{})==juce::var(true))continue;
                const auto id=item.getProperty("id",{}),name=item.getProperty("name",{});
                if(!id.isString()||!name.isString()||name.toString().isEmpty())continue;
                const auto host=id.toString();
                if(host.getNumBytesAsUTF8()>256){result.truncated=true;continue;} // existing native LOAD_INSERT contract
                if(builtin){
                    if(item.getProperty("showInPicker",{})!=juce::var(true)||host.containsChar('|'))continue;
                }else{
                    const auto path=item.getProperty("path",{});
                    if(!path.isString()||path.toString().isEmpty()||!host.startsWith(path.toString()+"|"))continue;
                }
                if(result.rows.size()>=maxRows){result.truncated=true;break;}
                auto wire=wireId(host);
                if(wire.isEmpty()||(!builtin&&!wire.startsWith("host-vst3:"))||!ids.insert(wire.toStdString()).second)continue;
                result.rows.push_back({wire,host,label(name.toString(),"FX"),label(item.getProperty("vendor",{}).toString(),""),
                    label(item.getProperty("category",{}).toString(),builtin?"Built-in":"VST3"),
                    builtin,item.getProperty("favorite",{})==juce::var(true),item.getProperty("source",{})==juce::var("factory")});
            }
        };
        add(raw.getProperty("builtIns",{}),true);add(raw.getProperty("items",{}),false);
        return result;
    }
    static juce::String resolve(const Inventory& inv,const juce::String& wire){
        for(const auto& row:inv.rows)
            if(row.wire==wire&&(row.builtin||!inv.scanning))return row.host;
        return {};
    }
    static juce::var presentation(const Inventory& inv,bool canScan){
        if(!inv.available)return {};
        juce::var result(new juce::DynamicObject());auto& d=*result.getDynamicObject();
        juce::Array<juce::var> builtIns,items;
        for(const auto& row:inv.rows){
            juce::var item(new juce::DynamicObject());auto& a=*item.getDynamicObject();
            a.setProperty("id",row.wire);a.setProperty("name",row.name);a.setProperty("vendor",row.vendor);
            a.setProperty("category",row.category);a.setProperty("favorite",row.favorite);
            a.setProperty("hidden",false);a.setProperty("showInPicker",true);
            if(row.managed)a.setProperty("source","factory");
            (row.builtin?builtIns:items).add(item);
        }
        d.setProperty("builtIns",juce::var(builtIns));d.setProperty("items",juce::var(items));
        d.setProperty("scanning",inv.scanning);d.setProperty("remoteCanScan",canScan&&!inv.scanning);
        d.setProperty("remoteTruncated",inv.truncated);
        d.setProperty("message",inv.scanning?"Scanning host VST3 metadata":
            inv.truncated?"Some host plug-ins exceed catalogue limits":"");
        return result;
    }
    static juce::String revision(const juce::var& value){
        if(!value.isObject())return {};
        const auto json=juce::JSON::toString(value,true).toStdString();
        std::array<unsigned char,32> hash{};std::size_t bytes=0;
        if(EVP_Q_digest(nullptr,"SHA256",nullptr,json.data(),json.size(),hash.data(),&bytes)!=1||bytes!=hash.size())return {};
        static constexpr char hex[]="0123456789abcdef";std::string token;
        token.reserve(hash.size()*2);
        for(auto c:hash){token.push_back(hex[c>>4]);token.push_back(hex[c&15]);}
        return juce::String(token);
    }
    static bool validRevision(std::string_view s)noexcept{
        if(s.size()!=64)return false;
        return std::all_of(s.begin(),s.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');});
    }
};
}
