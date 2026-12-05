// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include <charconv>
#include <cmath>
#include <cstddef>
#include <string_view>
#include <system_error>

// The one number of the SVG textures (SvgTexture.cpp checks with it, SvgImage.cpp reads with it, so they cannot disagree):
// [+-]? (digits ('.' digits*)? | '.' digits+) ([eE] [+-]? digits+)?, at most 24 characters, finite, at most 1,000,000 in size.
// The grammar is checked BEFORE the conversion, because std::from_chars accepts "inf", "nan" and hexadecimal forms that SVG does not.
namespace galleon::keyboard::svg {

inline constexpr double MaxMagnitude = 1.0e6;
inline constexpr std::size_t MaxNumberChars = 24;

[[nodiscard]] inline bool isDigitChar(char c)
{
    return c >= '0' && c <= '9';
}

// Reads one number at `i` of `s`; on success `i` is just after it. On failure `i` is not moved.
[[nodiscard]] inline bool scanNumber(std::string_view s, std::size_t &i, double &out)
{
    const std::size_t start = i;
    std::size_t j = i;
    if (j < s.size() && (s[j] == '+' || s[j] == '-'))
        ++j;
    std::size_t digits = 0;
    while (j < s.size() && isDigitChar(s[j])) {
        ++j;
        ++digits;
    }
    if (j < s.size() && s[j] == '.') {
        ++j;
        while (j < s.size() && isDigitChar(s[j])) {
            ++j;
            ++digits;
        }
    }
    if (digits == 0)
        return false;
    if (j < s.size() && (s[j] == 'e' || s[j] == 'E')) {
        std::size_t k = j + 1;
        if (k < s.size() && (s[k] == '+' || s[k] == '-'))
            ++k;
        std::size_t exponent = 0;
        while (k < s.size() && isDigitChar(s[k])) {
            ++k;
            ++exponent;
        }
        if (exponent > 0)
            j = k;
    }
    if (j - start > MaxNumberChars)
        return false;
    std::size_t from = start;
    if (s[from] == '+')
        ++from;
    double value = 0.0;
    const auto result = std::from_chars(s.data() + from, s.data() + j, value);
    if (result.ec != std::errc{} || result.ptr != s.data() + j)
        return false;
    if (!std::isfinite(value) || std::fabs(value) > MaxMagnitude)
        return false;
    out = value;
    i = j;
    return true;
}

} // namespace galleon::keyboard::svg
