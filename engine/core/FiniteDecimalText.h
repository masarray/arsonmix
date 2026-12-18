// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <charconv>
#include <cmath>
#include <string_view>
#include <type_traits>
#if defined(__APPLE__)
#include <cstdlib>
#include <locale.h>
#include <string>
#endif

namespace armix::numeric {
// Control/worker-only. Apple libc++ has no floating from_chars on our runner.
// Keep C decimal semantics independent of the system/app locale on every OS.
template<class Float>
bool parseFiniteDecimal(std::string_view text, Float& output) noexcept
{
    static_assert(std::is_same_v<Float, float> || std::is_same_v<Float, double>);
    if (text.empty()) return false;
    Float value{};
#if defined(__APPLE__)
    // Match from_chars' general grammar where strto*_l is more permissive:
    // no leading spaces, plus, or hexadecimal; require a complete parse.
    const auto first = text.front();
    if ((first != '-' && first != '.' && !(first >= '0' && first <= '9')) ||
        text.find_first_of("xX") != std::string_view::npos)
        return false;
    struct CLocale {
        locale_t value = newlocale(LC_NUMERIC_MASK, "C", nullptr);
        ~CLocale() { if (value) freelocale(value); }
    };
    static const CLocale locale;
    if (!locale.value) return false;
    try {
        const std::string terminated(text);
        char* end = nullptr;
        if constexpr (std::is_same_v<Float, float>)
            value = strtof_l(terminated.c_str(), &end, locale.value);
        else
            value = strtod_l(terminated.c_str(), &end, locale.value);
        if (end != terminated.data() + terminated.size()) return false;
        // from_chars rejects magnitudes rounded down to zero, not true zero.
        if (value == Float{}) {
            const auto mantissa = text.substr(0, text.find_first_of("eE"));
            if (mantissa.find_first_of("123456789") != std::string_view::npos)
                return false;
        }
    } catch (...) { return false; }
#else
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, value, std::chars_format::general);
    if (parsed.ec != std::errc{} || parsed.ptr != end) return false;
#endif
    if (!std::isfinite(value)) return false;
    output = value;
    return true;
}
}
