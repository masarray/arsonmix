// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <cmath>

namespace armix::ui::popup {
struct Point { int x=0,y=0; };
struct Size { int w=0,h=0; };
struct Box { int x=0,y=0,w=0,h=0; };
struct Grab { double x=.5,y=.5; };

constexpr Box fit(Box work,Size desired,Point at) noexcept {
    const auto w=std::clamp(desired.w,0,std::max(0,work.w));
    const auto h=std::clamp(desired.h,0,std::max(0,work.h));
    return {std::clamp(at.x,work.x,work.x+std::max(0,work.w-w)),
            std::clamp(at.y,work.y,work.y+std::max(0,work.h-h)),w,h};
}
constexpr Box firstPlacement(Box work,Size desired) noexcept {
    // Logical pixels. Work area excludes the taskbar; leave additional room
    // near the right/bottom edge for the system tray and its controls.
    const auto roomRight=std::min(128,std::max(8,work.w/8));
    return fit(work,desired,{work.x+work.w-desired.w-roomRight,
                            work.y+work.h-desired.h-20});
}
constexpr Grab grabAt(Box current,Point cursor) noexcept {
    return {std::clamp(double(cursor.x-current.x)/std::max(1,current.w),0.,1.),
            std::clamp(double(cursor.y-current.y)/std::max(1,current.h),0.,1.)};
}
inline Box underCursor(Box work,Size desired,Grab grab,Point cursor) noexcept {
    const auto w=std::clamp(desired.w,0,std::max(0,work.w));
    const auto h=std::clamp(desired.h,0,std::max(0,work.h));
    // Keep the same relative grab point when the peer changes DPI.
    return fit(work,{w,h},{cursor.x-static_cast<int>(std::lround(grab.x*w)),
                          cursor.y-static_cast<int>(std::lround(grab.y*h))});
}
} // namespace armix::ui::popup
