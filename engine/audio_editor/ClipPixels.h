// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "EditorProject.h"

namespace armix::editor {
// Shared timeline/overview geometry, compiled by the portable core test.
// Project frame coordinates remain authoritative; only visible pixels are
// emitted. Compute each clip end once and avoid off-viewport rectangles.
struct ClipPixels { int x{},width{}; };
inline std::optional<ClipPixels> clipPixels(const Clip& clip,Range viewport,int width) noexcept {
    if(!viewport.valid()||width<=0)return {};
    const Frame first=std::max(clip.start,viewport.begin);
    const Frame last=std::min(clip.end(),viewport.end);
    if(last<=first)return {};
    const auto pixel=[&](Frame f){
        return std::clamp(static_cast<int>(std::llround(double(f-viewport.begin)*width/viewport.length())),0,width);
    };
    const int left=std::min(width-1,pixel(first));
    const int right=std::max(left+1,pixel(last));
    return ClipPixels{left,right-left};
}
} // namespace armix::editor
