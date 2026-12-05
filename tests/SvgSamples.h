// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

// A small SVG texture that is on the list of lib/keyboard/SvgTexture.h, for the tests of the keys effects. It is in a header because moc, which reads the
// test files, takes the `#` of a colour inside a raw string literal for a preprocessor directive.
namespace svgsamples {

inline constexpr const char *Simple = R"(<svg viewBox="0 0 10 10"><rect width="10" height="10" fill="#123"/></svg>)";

// `inside` between the tags of a small valid root.
inline std::string wrapped(const std::string &inside)
{
    return R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 40">)" + inside + "</svg>";
}

inline std::string rectFilled(const std::string &fill)
{
    return wrapped(R"(<rect width="1" height="1" fill=")" + fill + R"("/>)");
}

inline std::string rectAt(const std::string &x)
{
    return wrapped(R"(<rect x=")" + x + R"(" width="1" height="1"/>)");
}

inline std::string entityBomb()
{
    return R"(<!DOCTYPE lolz [<!ENTITY lol "lol"><!ENTITY lol2 "&lol;&lol;&lol;">]>)" + wrapped("<g>&lol2;</g>");
}

} // namespace svgsamples
