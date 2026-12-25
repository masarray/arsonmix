// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace armix::browser {
// CEF's pixels contain a complete BGRA frame; dirtyRects are in pixel
// coordinates. A single conservative bounding box is bounded work/storage.
// The previous published frame is retained while the reader owns the mailbox.
struct BrowserPixelDamage {
    int left{},top{},right{},bottom{};
    bool empty()const noexcept{return left>=right||top>=bottom;}
    static BrowserPixelDamage full(int w,int h)noexcept{return {0,0,w,h};}
    void merge(BrowserPixelDamage b)noexcept{
        if(b.empty())return;
        if(empty()){*this=b;return;}
        left=std::min(left,b.left);top=std::min(top,b.top);
        right=std::max(right,b.right);bottom=std::max(bottom,b.bottom);
    }
    void include(int x,int y,int w,int h,int surfaceW,int surfaceH)noexcept{
        if(w<=0||h<=0)return;
        const auto clip=[](std::int64_t n,int limit){return int(std::clamp(n,std::int64_t{0},std::int64_t{limit}));};
        merge({clip(x,surfaceW),clip(y,surfaceH),clip(std::int64_t{x}+w,surfaceW),clip(std::int64_t{y}+h,surfaceH)});
    }
};
template<class Rects>
BrowserPixelDamage browserPaintDamage(const Rects& rects,int w,int h)noexcept{
    // An absent, invalid or unusually large list is a conservative full copy.
    if(rects.empty()||rects.size()>64)return BrowserPixelDamage::full(w,h);
    BrowserPixelDamage damage;
    for(const auto& r:rects)damage.include(r.x,r.y,r.width,r.height,w,h);
    return damage.empty()?BrowserPixelDamage::full(w,h):damage;
}
inline std::size_t copyBrowserPixels(void* dst,const void* src,int stride,BrowserPixelDamage box)noexcept{
    if(box.empty())return 0;
    auto* out=static_cast<unsigned char*>(dst);
    const auto* in=static_cast<const unsigned char*>(src);
    const auto rowBytes=std::size_t(stride)*4,span=std::size_t(box.right-box.left)*4;
    if(box.left==0&&box.right==stride){
        const auto offset=std::size_t(box.top)*rowBytes;
        const auto bytes=std::size_t(box.bottom-box.top)*rowBytes;
        std::memcpy(out+offset,in+offset,bytes);return bytes;
    }
    for(int y=box.top;y<box.bottom;++y){
        const auto offset=std::size_t(y)*rowBytes+std::size_t(box.left)*4;
        std::memcpy(out+offset,in+offset,span);
    }
    return std::size_t(box.bottom-box.top)*span;
}
class BrowserViewportPixels final {
public:
    bool empty()const noexcept{return pixels_.empty();}
    int width()const noexcept{return width_;}
    int height()const noexcept{return height_;}
    // Caller validates dimensions and buffer as part of existing CEF contract.
    template<class Rects>
    std::size_t accept(const void* buffer,int w,int h,const Rects& rects,bool newDocument){
        const bool resized=w!=width_||h!=height_;
        if(resized){
            pixels_.resize(std::size_t(w)*h);width_=w;height_=h;
            pending_={};forceFull_=true;
        }
        const auto changed=(resized||newDocument)?BrowserPixelDamage::full(w,h):browserPaintDamage(rects,w,h);
        const auto copied=copyBrowserPixels(pixels_.data(),buffer,w,changed);
        pending_.merge(changed);return copied;
    }
    // Popup moves, hide/show and resize need complete base recomposition.
    void invalidatePublication()noexcept{forceFull_=true;}
    // Called ONLY after the mailbox lock is acquired. Pending damage is never
    // lost if a publish is skipped. Shared layout/ABI and full-image semantics
    // are unchanged for old mixer versions.
    std::size_t publish(void* dst,bool overlayOrSizeChange)noexcept{
        const auto damage=forceFull_||overlayOrSizeChange?BrowserPixelDamage::full(width_,height_):pending_;
        const auto copied=copyBrowserPixels(dst,pixels_.data(),width_,damage);
        pending_={};forceFull_=false;return copied;
    }
private:
    std::vector<std::uint32_t> pixels_;
    int width_{},height_{};
    BrowserPixelDamage pending_;
    bool forceFull_=true;
};
}
