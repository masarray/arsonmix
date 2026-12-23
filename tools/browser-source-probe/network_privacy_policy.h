// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <algorithm>
#include <string_view>
#if defined(ARMIX_NETWORK_PRIVACY_ADAWAY)
#include "browser_adaway_hosts.h"
#endif

namespace armix::browser::privacy {
// Host/path examples are documented by Google Ad Manager:
// https://support.google.com/admanager/answer/7501422
// https://support.google.com/admanager/answer/10358597
// This is a small fixed policy, not a copy of any legacy filter or rule feed.
// Shared last-two-label suffixes fail open. This is not PSL site classification.
constexpr std::string_view dnsTail(std::string_view host) noexcept {
    const auto last=host.rfind('.');
    if(last==0||last==std::string_view::npos||last==host.size()-1)return {};
    const auto previous=host.rfind('.',last-1);
    return previous==std::string_view::npos?host:host.substr(previous+1);
}
constexpr bool blocks(std::string_view scheme, std::string_view host,
                      std::string_view port, std::string_view path,
                      std::string_view source) noexcept {
    if (scheme!="https" || (!port.empty() && port!="443") || dnsTail(source).empty() ||
        dnsTail(host).empty() || dnsTail(source)==dnsTail(host)) return false;
    if (host=="pagead2.googlesyndication.com")
        return path.starts_with("/pagead/");
    if (host=="googleads.g.doubleclick.net")
        return path=="/pagead/ads" || path.starts_with("/pagead/ads/");
    if (host=="securepubads.g.doubleclick.net")
        return path=="/gampad/ads" || path=="/gampad/ad";
#if defined(ARMIX_NETWORK_PRIVACY_ADAWAY)
    return std::binary_search(adAwayHosts.begin(),adAwayHosts.end(),host);
#else
    return false;
#endif
}
}
