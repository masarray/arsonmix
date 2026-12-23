// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <string_view>

namespace armix::browser::privacy {
// Host/path examples are documented by Google Ad Manager:
// https://support.google.com/admanager/answer/7501422
// https://support.google.com/admanager/answer/10358597
// This is a small fixed policy, not a copy of any legacy filter or rule feed.
constexpr bool blocks(std::string_view scheme, std::string_view host,
                      std::string_view port, std::string_view path) noexcept {
    if (scheme!="https" || (!port.empty() && port!="443")) return false;
    if (host=="pagead2.googlesyndication.com")
        return path.starts_with("/pagead/");
    if (host=="googleads.g.doubleclick.net")
        return path=="/pagead/ads" || path.starts_with("/pagead/ads/");
    if (host=="securepubads.g.doubleclick.net")
        return path=="/gampad/ads" || path=="/gampad/ad";
    return false;
}
}
