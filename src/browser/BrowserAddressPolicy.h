// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <string>
#include <string_view>

namespace armix::browser {
inline constexpr std::string_view youtubeHome="https://www.youtube.com/";
inline constexpr char youtubeWelcome[]="https://www.youtube.com/watch?v=xTgwuDeJuqU&list=PLMsF6yrKIFI0";
constexpr bool browserWelcomePending(std::string_view installed,std::string_view seen) noexcept {
    // Portable installs have no Setup token. Keep their existing preferences.
    return !installed.empty() && installed!=seen;
}
struct AddressService {std::string_view alias, completion, url;};
inline constexpr std::array<AddressService,11> addressServices{{
    {"youtube","youtube.com",youtubeHome},
    {"youtube music","youtube music","https://music.youtube.com/"},
    {"google","google.com","https://www.google.com/"},
    {"spotify","spotify.com","https://open.spotify.com/"},
    {"apple music","apple music","https://music.apple.com/"},
    {"soundcloud","soundcloud.com","https://soundcloud.com/"},
    {"deezer","deezer.com","https://www.deezer.com/"},
    {"tidal","tidal.com","https://tidal.com/"},
    {"bandcamp","bandcamp.com","https://bandcamp.com/"},
    {"mixcloud","mixcloud.com","https://www.mixcloud.com/"},
    {"vimeo","vimeo.com","https://vimeo.com/"}
}};
inline bool asciiSpace(char c) noexcept {return c==' '||c=='\t'||c=='\r'||c=='\n'||c=='\f'||c=='\v';}
inline bool asciiAlpha(char c) noexcept {return (c>='a'&&c<='z')||(c>='A'&&c<='Z');}
inline bool asciiDigit(char c) noexcept {return c>='0'&&c<='9';}
inline std::string lowerAscii(std::string_view s){
    std::string out(s);for(auto& c:out)if(c>='A'&&c<='Z')c=char(c-'A'+'a');return out;
}
inline bool startsWith(std::string_view s,std::string_view prefix) noexcept{return s.substr(0,prefix.size())==prefix;}
inline std::string_view trimAddress(std::string_view s) noexcept{
    while(!s.empty()&&asciiSpace(s.front()))s.remove_prefix(1);
    while(!s.empty()&&asciiSpace(s.back()))s.remove_suffix(1);
    return s;
}
inline bool addressHasSpaceOrControl(std::string_view s) noexcept{
    for(unsigned char c:s)if(c<=32||c==127)return true;
    return false;
}
inline bool isHttpAddress(std::string_view s){
    const auto lower=lowerAscii(s);
    const auto scheme=startsWith(lower,"https://")?8u:startsWith(lower,"http://")?7u:0u;
    if(!scheme||addressHasSpaceOrControl(s))return false;
    const auto authority=s.substr(scheme,s.find_first_of("/?#",scheme)-scheme);
    return !authority.empty()&&authority.find('\\')==std::string_view::npos;
}
inline bool implicitWebHost(std::string_view s){
    if(addressHasSpaceOrControl(s)||s.find("://")!=std::string_view::npos||
       s.find('\\')!=std::string_view::npos)return false;
    auto host=s.substr(0,s.find_first_of("/?#"));
    const auto colon=host.find(':');
    if(colon!=std::string_view::npos){
        auto port=host.substr(colon+1);if(port.empty()||port.size()>5)return false;
        unsigned number=0;for(char c:port){if(!asciiDigit(c))return false;number=number*10+unsigned(c-'0');}
        if(number==0||number>65535)return false;
        host=host.substr(0,colon);
    }
    if(host=="localhost")return true;
    unsigned labels=0;bool allNumeric=true;bool ipv4Valid=true;
    std::string_view last;
    while(!host.empty()){
        const auto dot=host.find('.');const auto part=host.substr(0,dot);
        if(part.empty()||part.size()>63||part.front()=='-'||part.back()=='-')return false;
        bool numeric=true;unsigned octet=0;
        for(char c:part){
            if(!asciiAlpha(c)&&!asciiDigit(c)&&c!='-')return false;
            if(!asciiDigit(c))numeric=false;
            else if(part.size()<=3)octet=octet*10+unsigned(c-'0');
        }
        allNumeric=allNumeric&&numeric;ipv4Valid=ipv4Valid&&numeric&&part.size()<=3&&octet<=255;
        ++labels;last=part;
        if(dot==std::string_view::npos)break;
        host.remove_prefix(dot+1);if(host.empty())return false;
    }
    if(allNumeric)return labels==4&&ipv4Valid;
    if(labels<2||last.size()<2)return false;
    for(char c:last)if(!asciiAlpha(c)&&c!='-')return false;
    return true;
}
inline std::string escapeSearch(std::string_view s){
    constexpr char hex[]="0123456789ABCDEF";std::string out;out.reserve(s.size());
    for(unsigned char c:s){
        if(asciiAlpha(char(c))||asciiDigit(char(c))||c=='-'||c=='_'||c=='.'||c=='~')out+=char(c);
        else{out+='%';out+=hex[c>>4];out+=hex[c&15];}
    }return out;
}
inline std::string resolveAddress(std::string_view raw){
    raw=trimAddress(raw);if(raw.empty())return {};
    // The broker accepts the literal lower-case HTTP(S) protocol; retain
    // path/query case and normalize only the scheme.
    if(isHttpAddress(raw)){
        const auto end=raw.find(':');
        return lowerAscii(raw.substr(0,end))+std::string(raw.substr(end));
    }
    const auto key=lowerAscii(raw);
    if(key=="yt")return std::string(youtubeHome);
    if(key=="applemusic"||key=="music.apple.com")return "https://music.apple.com/";
    if(key=="music.youtube.com")return "https://music.youtube.com/";
    for(const auto& service:addressServices)
        if(key==service.alias||key==service.completion)return std::string(service.url);
    if(implicitWebHost(raw))return "https://"+std::string(raw);
    return "https://www.google.com/search?q="+escapeSearch(raw);
}
// One bounded local prefix match. No network, history scraping or keystroke
// telemetry. The selected suffix is replaceable, never a committed navigation.
inline std::string completeAddress(std::string_view raw){
    if(raw.empty()||raw.size()>40||asciiSpace(raw.front()))return {};
    const auto key=lowerAscii(raw);
    for(const auto& service:addressServices)
        if(key.size()<service.completion.size()&&startsWith(service.completion,key))
            return std::string(raw)+std::string(service.completion.substr(raw.size()));
    return {};
}
} // namespace armix::browser
