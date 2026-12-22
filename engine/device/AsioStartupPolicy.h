// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <span>
#include <string_view>

namespace armix::device
{
// A same-named duplex driver is not a physical interface receipt.
// The Windows vendor package/PnP probe owns proof; aggregate ASIO4ALL
// is always an explicit user selection, never first-run preference.
class AsioStartupPolicy final
{
public:
    template<class Char>
    static constexpr bool isAggregateName(std::basic_string_view<Char> name) noexcept {
        while(!name.empty()&&(name.front()==Char(' ')||name.front()==Char('\t')))name.remove_prefix(1);
        constexpr std::string_view prefix="asio4all";
        if(name.size()<prefix.size())return false;
        for(std::size_t i=0;i<prefix.size();++i){
            auto c=name[i];
            if(c>=Char('A')&&c<=Char('Z'))c=Char(c+Char('a'-'A'));
            if(c!=Char(prefix[i]))return false;
        }
        return true;
    }
    static constexpr bool preferAsio(std::span<const std::string_view> captures,
                           std::span<const std::string_view> renders,
                           bool verifiedDedicated=false) noexcept {
        return verifiedDedicated&&captures.size()==1&&renders.size()==1&&
            !captures.front().empty()&&captures.front()==renders.front()&&
            !isAggregateName(captures.front());
    }
};
} // namespace armix::device
