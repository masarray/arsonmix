// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <optional>

namespace armix::ui {
// One screen-coordinate anchor for a caption gesture. Never feed the
// moving window's local coordinates back into placement. UI thread only.
class FloatingCaptionDrag final {
public:
    struct Point { int x=0,y=0; friend bool operator==(Point,Point)=default; };

    void begin(Point pointer,Point window) noexcept {
        pointer_=pointer;window_=window;last_=window;pressed_=true;armed_=false;
    }
    void end() noexcept {pressed_=armed_=false;}

    std::optional<Point> move(Point pointer) noexcept {
        if(!pressed_)return {};
        const auto dx=pointer.x-pointer_.x,dy=pointer.y-pointer_.y;
        // Ignore synthesized same-pixel drag events and ordinary click jitter.
        if(!armed_&&dx*dx+dy*dy<16)return {};
        armed_=true;
        Point next{window_.x+dx,window_.y+dy};
        if(next==last_)return {};
        last_=next;return next;
    }
private:
    Point pointer_,window_,last_;
    bool pressed_=false,armed_=false;
};
}
