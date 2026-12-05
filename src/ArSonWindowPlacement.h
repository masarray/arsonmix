// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <charconv>
#include <optional>
#include <string_view>

namespace armix::windowchrome {
struct WindowBounds {
    int x{}, y{}, width{}, height{};
    constexpr bool operator==(const WindowBounds&) const = default;
};
inline constexpr int minimumMixerWidth = 584, minimumMixerHeight = 650;
inline constexpr int maximumMixerWidth = 3840, maximumMixerHeight = 2160;

inline std::optional<WindowBounds> parseWindowPlacement(std::string_view text) noexcept
{
    if (!text.starts_with("v1 ") || text.size() > 80) return {};
    text.remove_prefix(3);
    WindowBounds result;
    for (auto* field : { &result.x, &result.y, &result.width, &result.height }) {
        if (text.empty()) return {};
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), *field);
        if (error != std::errc{}) return {};
        text.remove_prefix(static_cast<std::size_t>(end - text.data()));
        if (field != &result.height) {
            if (text.empty() || text.front() != ' ') return {};
            text.remove_prefix(1);
        }
    }
    if (!text.empty() || result.x < -100000 || result.x > 100000 ||
        result.y < -100000 || result.y > 100000 ||
        result.width < minimumMixerWidth || result.width > maximumMixerWidth ||
        result.height < minimumMixerHeight || result.height > maximumMixerHeight) return {};
    return result;
}

// All dimensions use JUCE desktop logical units. If a small work area cannot
// fit the compact minimum, pin the top-left so the caption stays operable.
constexpr WindowBounds fitWindowPlacement(WindowBounds target, WindowBounds work,
                                           bool center) noexcept
{
    const int maxW = std::clamp(work.width, minimumMixerWidth, maximumMixerWidth);
    const int maxH = std::clamp(work.height, minimumMixerHeight, maximumMixerHeight);
    const int w = std::clamp(target.width, minimumMixerWidth, maxW);
    const int h = std::clamp(target.height, minimumMixerHeight, maxH);
    const int spareX = std::max(0, work.width - w), spareY = std::max(0, work.height - h);
    return { center ? work.x + spareX / 2 : std::clamp(target.x, work.x, work.x + spareX),
             center ? work.y + spareY / 2 : std::clamp(target.y, work.y, work.y + spareY), w, h };
}
}
