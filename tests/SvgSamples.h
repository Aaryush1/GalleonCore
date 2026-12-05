// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

// A small SVG texture that is on the list of lib/keyboard/SvgTexture.h, for the tests of the keys effects. It is in a header because moc, which reads the
// test files, takes the `#` of a colour inside a raw string literal for a preprocessor directive.
namespace svgsamples {

inline constexpr const char *Simple = R"(<svg viewBox="0 0 10 10"><rect width="10" height="10" fill="#123"/></svg>)";

// Pictures of 100 by 100, for the tests that look at the colour of a point.
inline constexpr const char *RedSquareInTheMiddle = R"x(<svg viewBox="0 0 100 100"><rect x="25" y="25" width="50" height="50" fill="#ff0000"/></svg>)x";
inline constexpr const char *DefaultFillIsBlack = R"x(<svg viewBox="0 0 100 100"><rect width="100" height="100"/></svg>)x";
inline constexpr const char *RedThenBlueOver = R"x(<svg viewBox="0 0 100 100"><rect width="100" height="100" fill="#f00"/><circle cx="50" cy="50" r="20" fill="#00f"/></svg>)x";
inline constexpr const char *HalfOpaque = R"x(<svg viewBox="0 0 100 100"><rect width="100" height="100" fill="#fff" opacity="0.5"/></svg>)x";
inline constexpr const char *HorizontalGradient = R"x(<svg viewBox="0 0 100 100"><defs><linearGradient id="g"><stop offset="0" stop-color="#ff0000"/><stop offset="1" stop-color="#0000ff"/></linearGradient></defs><rect width="100" height="100" fill="url(#g)"/></svg>)x";
inline constexpr const char *RadialGradient = R"x(<svg viewBox="0 0 100 100"><defs><radialGradient id="g"><stop offset="0" stop-color="#ffffff"/><stop offset="1" stop-color="#000000"/></radialGradient></defs><rect width="100" height="100" fill="url(#g)"/></svg>)x";
inline constexpr const char *StrokedLine = R"x(<svg viewBox="0 0 100 100"><line x1="0" y1="50" x2="100" y2="50" stroke="#00ff00" stroke-width="10"/></svg>)x";
inline constexpr const char *MovedSquare = R"x(<svg viewBox="0 0 100 100"><g transform="translate(50 0)"><rect width="50" height="100" fill="#f00"/></g></svg>)x";
inline constexpr const char *ScaledSquare = R"x(<svg viewBox="0 0 100 100"><rect width="10" height="10" fill="#f00" transform="scale(5)"/></svg>)x";
inline constexpr const char *Triangle = R"x(<svg viewBox="0 0 100 100"><path d="M0 0 L100 0 L0 100 Z" fill="#f00"/></svg>)x";
inline constexpr const char *RingWithAHole = R"x(<svg viewBox="0 0 100 100"><path d="M0 0 H100 V100 H0 Z M25 25 H75 V75 H25 Z" fill="#f00" fill-rule="evenodd"/></svg>)x";
inline constexpr const char *Curve = R"x(<svg viewBox="0 0 100 100"><path d="M0 100 Q50 -100 100 100 Z" fill="#f00"/></svg>)x";
inline constexpr const char *NoFill = R"x(<svg viewBox="0 0 100 100"><rect width="100" height="100" fill="none"/></svg>)x";
inline constexpr const char *ReflectedGradient = R"x(<svg viewBox="0 0 100 100"><defs><linearGradient id="g" x1="0" x2="50" gradientUnits="userSpaceOnUse" spreadMethod="reflect"><stop offset="0" stop-color="#000"/><stop offset="1" stop-color="#fff"/></linearGradient></defs><rect width="100" height="100" fill="url(#g)"/></svg>)x";
inline constexpr const char *Script = R"x(<svg viewBox="0 0 100 100"><script>alert(1)</script></svg>)x";

inline constexpr const char *LeftRedRightBlue = R"x(<svg viewBox="0 0 100 100"><rect width="50" height="100" fill="#ff0000"/><rect x="50" width="50" height="100" fill="#0000ff"/></svg>)x";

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
