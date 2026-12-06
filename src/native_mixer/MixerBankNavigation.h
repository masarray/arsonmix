// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cstddef>

namespace armix::native_mixer {
// Approved /preview/ comfort bank geometry; Figma 06 at 1920px
// contains ten equal-width input cells plus a separately pinned MAIN.
constexpr std::size_t comfortBankCapacity(int width){
    const int full=std::max(0,width-28);
    const int minimum=width<=760?std::clamp(full/4,130,150):150;
    return static_cast<std::size_t>(std::clamp((full+2)/minimum-1,1,10));
}
struct BankRange {
    std::size_t first{},last{};
    bool operator==(const BankRange&) const = default;
};
constexpr std::size_t bankCount(std::size_t count,std::size_t width){
    return count==0||width==0 ? 1 : 1+(count-1)/width;
}
constexpr BankRange bankRange(std::size_t page,std::size_t count,std::size_t width){
    if(!count||!width)return {};
    const auto start=std::min(page,bankCount(count,width)-1)*width;
    return {start+1,start+std::min(width,count-start)};
}
constexpr std::size_t stepBank(std::size_t page,std::size_t pages,int direction){
    if(pages<=1)return 0;
    const auto selected=std::min(page,pages-1);
    if(direction<0)return selected?selected-1:pages-1;
    if(direction>0)return selected+1==pages?0:selected+1;
    return selected;
}
constexpr std::size_t reflowBank(std::size_t page,std::size_t oldWidth,std::size_t newWidth,std::size_t count){
    const auto range=bankRange(page,count,oldWidth);
    return range.first&&newWidth ? (range.first-1)/newWidth : 0;
}
}
