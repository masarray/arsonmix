// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string_view>

namespace armix::browser {
// Small session-only diagnostic, not a request filter or audio dependency.
// Call under the transport's nonblocking slot lock. Host keys are exact
// canonical top-level hosts; URLs have already been stripped of credentials,
// query and fragment by the broker's CEF parser.
struct BrowserBlockedRequests {
    static constexpr std::size_t siteCapacity=8,recentCapacity=8,hostCapacity=254,urlCapacity=384;
    struct Entry { std::array<char,urlCapacity> url{}; };
    struct Site {
        std::array<char,hostCapacity> host{};
        std::uint64_t total{},lastTouched{};
        std::uint32_t recent{};
        std::array<Entry,recentCapacity> entries{};
    };
    std::array<Site,siteCapacity> sites{};
    std::uint64_t clock{};
    static std::string_view view(const auto& a) noexcept {
        auto i=std::find(a.begin(),a.end(),'\0');return {a.data(),static_cast<std::size_t>(i-a.begin())};
    }
    static bool validHost(std::string_view host) noexcept {
        if(host.empty()||host.size()>=hostCapacity)return false;
        return std::all_of(host.begin(),host.end(),[](unsigned char c){return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='-';});
    }
    bool record(std::string_view host,std::string_view url) noexcept {
        if(!validHost(host)||url.empty()||url.size()>=urlCapacity||
           !(url.starts_with("https://")||url.starts_with("http://"))||
           url.find_first_of("?#\r\n")!=std::string_view::npos)return false;
        const auto authority=url.substr(url.find("://")+3);
        if(authority.substr(0,authority.find('/')).find('@')!=std::string_view::npos)return false;
        auto it=std::find_if(sites.begin(),sites.end(),[&](const Site& s){return view(s.host)==host;});
        if(it==sites.end()){
            it=std::min_element(sites.begin(),sites.end(),[](const Site& a,const Site& b){return a.lastTouched<b.lastTouched;});
            *it={};std::memcpy(it->host.data(),host.data(),host.size());
        }
        if(clock!=std::numeric_limits<std::uint64_t>::max())++clock;
        it->lastTouched=clock;
        if(it->total!=std::numeric_limits<std::uint64_t>::max())++it->total;
        // Newest distinct URL first. Repeated requests count, but do not flood the UI.
        auto n=std::min<std::size_t>(it->recent,recentCapacity);
        auto pos=std::find_if(it->entries.begin(),it->entries.begin()+n,[&](const Entry& e){return view(e.url)==url;})-it->entries.begin();
        if(static_cast<std::size_t>(pos)==n)n=std::min(n+1,recentCapacity);
        auto end=std::min<std::size_t>(static_cast<std::size_t>(pos),recentCapacity-1);
        for(auto j=end;j>0;--j)it->entries[j]=it->entries[j-1];
        it->entries[0]={};std::memcpy(it->entries[0].url.data(),url.data(),url.size());
        it->recent=static_cast<std::uint32_t>(n);return true;
    }
    Site snapshot(std::string_view host) const noexcept {
        if(!validHost(host))return {};
        for(const auto& s:sites)if(view(s.host)==host)return s;
        return {};
    }
};
}
