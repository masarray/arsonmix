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
    static constexpr const char* fileName = "shields-site-exceptions.txt";
    static constexpr std::size_t maxText = 4096;
    static constexpr std::size_t maxHosts = 16;
    static constexpr std::size_t maxHost = 253;

    enum class EditResult { invalidHost, full, unchanged, changed };
    struct Text {
        std::array<char, maxText> bytes{};
        std::size_t size{};
        [[nodiscard]] constexpr std::string_view view() const & noexcept { return {bytes.data(), size}; }
        std::string_view view() const && = delete;
    };
    static_assert(maxHosts * (maxHost + 1) <= maxText);

    // Editing callers distinguish a valid empty file from malformed input.
    // A failed parse never overwrites an existing policy.
    [[nodiscard]] static constexpr bool parseChecked(std::string_view text, ShieldsSiteExceptions& output) noexcept {
        ShieldsSiteExceptions next;
        if (text.size() > maxText) return false;
        while (!text.empty()) {
            const auto end = text.find('\n');
            auto line = text.substr(0, end);
            text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
            while (!line.empty() && whitespace(line.front())) line.remove_prefix(1);
            while (!line.empty() && whitespace(line.back())) line.remove_suffix(1);
            if (line.empty() || line.front() == '#') continue;
            const auto status = next.setExcluded(line, true);
            if (status == EditResult::invalidHost || status == EditResult::full) return false;
        }
        output = next;
        return true;
    }

    [[nodiscard]] static constexpr ShieldsSiteExceptions parse(std::string_view text) noexcept {
        ShieldsSiteExceptions output;
        (void)parseChecked(text, output);
        return output;
    }

    // One shared exact-host validation path for CEF and the settings editor.
    [[nodiscard]] constexpr EditResult setExcluded(std::string_view host, bool excluded) noexcept {
        if (!host.empty() && host.back() == '.') host.remove_suffix(1);
        if (!validHost(host)) return EditResult::invalidHost;
        const auto slot = find(host);
        if (slot != count_) {
            if (excluded) return EditResult::unchanged;
            for (std::size_t i = slot + 1; i < count_; ++i) hosts_[i - 1] = hosts_[i];
            hosts_[--count_] = {};
            return EditResult::changed;
        }
        if (!excluded) return EditResult::unchanged;
        if (count_ == maxHosts) return EditResult::full;
        auto& entry = hosts_[count_++];
        for (std::size_t i = 0; i < host.size(); ++i) entry[i] = lower(host[i]);
        return EditResult::changed;
    }

    [[nodiscard]] constexpr Text serialize() const noexcept {
        Text out;
        for (std::size_t i = 0; i < count_; ++i) {
            for (const char ch : std::string_view(hosts_[i].data())) out.bytes[out.size++] = ch;
            out.bytes[out.size++] = '\n';
        }
        return out;
    }

    [[nodiscard]] constexpr bool empty() const noexcept { return count_ == 0; }

    // Callers pass a canonical URL host, not a URL, referrer, or request target.
    [[nodiscard]] constexpr bool contains(std::string_view host) const noexcept {
        if (host.empty()) return false;
        if (host.back() == '.') host.remove_suffix(1);
        return find(host) != count_;
    }

private:
    [[nodiscard]] constexpr std::size_t find(std::string_view host) const noexcept {
        for (std::size_t i = 0; i < count_; ++i) {
            const std::string_view stored(hosts_[i].data());
            if (stored.size() != host.size()) continue;
            std::size_t j = 0;
            while (j < host.size() && stored[j] == lower(host[j])) ++j;
            if (j == host.size()) return i;
        }
        return count_;
    }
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
