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
// A visible SoundPad takes the last input column, not a new outer column
// and never an overlay. At minimum width keep one usable input per page.
constexpr std::size_t responsiveBankCapacity(int width,bool soundPadOpen){
    const auto inputs=comfortBankCapacity(width);
    return soundPadOpen&&inputs>1 ? inputs-1 : inputs;
}
struct BankColumns {
    static constexpr int railWidth=28;
    int width;
    std::size_t inputs;
    bool soundPad;
    constexpr std::size_t mainIndex() const noexcept { return inputs+(soundPad?1u:0u); }
    constexpr int boundary(std::size_t i) const noexcept {
        const auto rail=std::clamp(width,0,railWidth);
        const auto count=mainIndex()+1;
        return rail+static_cast<int>((i*static_cast<std::size_t>(std::max(0,width-rail))+count/2)/count);
    }
};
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
