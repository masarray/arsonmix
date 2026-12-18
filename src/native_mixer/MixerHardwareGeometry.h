// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <array>
#include <algorithm>
#include <cstddef>
#include <optional>

namespace armix::native_mixer {
// Presentation only. No session, transport, driver, or audio state.
enum class KeyKind { tap, mute, solo, pfl };
enum class KeyFace { off, on, pre, idle, post, mixed };
struct Cell { int column, row; bool pflAtlas; };
constexpr std::optional<Cell> cell(KeyKind kind, KeyFace face) noexcept {
    if (kind == KeyKind::tap) {
        switch (face) {
            case KeyFace::pre: return Cell{0,0,false};
            case KeyFace::idle: return Cell{1,0,false};
            case KeyFace::post: return Cell{2,0,false};
            case KeyFace::mixed: return Cell{3,0,false};
            default: return {};
        }
    }
    if (face != KeyFace::off && face != KeyFace::on) return {};
    const int col = face == KeyFace::on ? 1 : 0;
    switch (kind) {
        case KeyKind::mute: return Cell{col,1,false};
        case KeyKind::solo: return Cell{col,2,false};
        case KeyKind::pfl: return Cell{col,0,true};
        default: return {};
    }
}
inline constexpr int cellWidth = 57, cellHeight = 30;
struct Rect { float x,y,w,h; };
constexpr Rect keyFaceBounds(Rect hit) noexcept {
    const auto w = std::min(hit.w,55.1f);
    const auto h = w * 30.0f / 57.0f;
    return {hit.x + (hit.w-w)*0.5f,hit.y+(hit.h-h)*0.5f,w,h};
}
// Scoped measured geometry from run 46980523898; not a general layout solver.
// Relative to the console strip at x=28,y=82, width=150.171875.
inline constexpr std::array<float,3> keyX{5.0f,52.71875f,100.4375f};
inline constexpr float keyY=429.5f,keyWidth=43.71875f,keyHeight=29.0f;
inline constexpr Rect channelCap{82.5f,550.0f,27.0f,54.0f};
inline constexpr Rect gainDial{45.578125f,209.5f,58.0f,58.0f};
}
