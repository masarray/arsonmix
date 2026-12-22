// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <array>
#include <cstddef>
#include <string_view>

namespace armix::browser {

// Explicit compatibility exceptions only. A site with no override inherits
// the global setting. An exact host key never also disables its subdomains.
class ShieldsSiteExceptions {
public:
    static constexpr std::size_t maxText = 4096;
    static constexpr std::size_t maxHosts = 16;
    static constexpr std::size_t maxHost = 253;

    [[nodiscard]] static constexpr ShieldsSiteExceptions parse(std::string_view text) noexcept {
        ShieldsSiteExceptions result;
        if (text.size() > maxText) return result;
        while (!text.empty()) {
            const auto end = text.find('\n');
            auto line = text.substr(0, end);
            text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
            while (!line.empty() && whitespace(line.front())) line.remove_prefix(1);
            while (!line.empty() && whitespace(line.back())) line.remove_suffix(1);
            if (line.empty() || line.front() == '#') continue;
            if (line.back() == '.') line.remove_suffix(1);
            if (!validHost(line)) return {};
            if (result.contains(line)) continue;
            if (result.count_ == maxHosts) return {};
            auto& entry = result.hosts_[result.count_++];
            for (std::size_t i = 0; i < line.size(); ++i) entry[i] = lower(line[i]);
        }
        return result;
    }

    [[nodiscard]] constexpr bool empty() const noexcept { return count_ == 0; }

    // Callers pass a canonical URL host, not a URL, referrer, or request target.
    [[nodiscard]] constexpr bool contains(std::string_view host) const noexcept {
        if (host.empty()) return false;
        if (host.back() == '.') host.remove_suffix(1);
        for (std::size_t i = 0; i < count_; ++i) {
            const std::string_view stored(hosts_[i].data());
            if (stored.size() != host.size()) continue;
            std::size_t j = 0;
            while (j < host.size() && stored[j] == lower(host[j])) ++j;
            if (j == host.size()) return true;
        }
        return false;
    }

private:
    static constexpr char lower(char c) noexcept { return c >= 'A' && c <= 'Z' ? char(c + 'a' - 'A') : c; }
    static constexpr bool whitespace(char c) noexcept { return c == ' ' || c == '\t' || c == '\r'; }
    static constexpr bool validHost(std::string_view host) noexcept {
        if (host.empty() || host.size() > maxHost || host.find('.') == std::string_view::npos) return false;
        std::size_t size = 0;
        char previous = 0;
        for (const char original : host) {
            const char c = lower(original);
            if (c == '.') {
                if (size == 0 || previous == '-') return false;
                size = 0;
            } else {
                if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c == '-' && size != 0)))
                    return false;
                if (++size > 63) return false;
            }
            previous = c;
        }
        return size > 0 && previous != '-';
    }
    std::array<std::array<char, maxHost + 1>, maxHosts> hosts_{};
    std::size_t count_{};
};

} // namespace armix::browser
