// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>

// The pages files of the tests of the theme offer. They are in a header because moc, which reads the test files, takes the `#` of a colour inside a raw string literal for a
// preprocessor directive.
namespace themeoffersamples {

// Two tabs, "Control" and "Music", each with a page.
inline QByteArray controlAndMusic()
{
    return R"({"version": 1, "home": "main",
        "themes": [{"name": "Control", "page": "main", "color": "#ffd600"}, {"name": "Music", "page": "music", "color": "#e53935"}],
        "pages": {"main": {"keys": [{"key": 0, "label": "Play", "action": {"type": "media", "command": "play-pause"}}]},
                  "music": {"keys": [{"key": 0, "label": "Next", "action": {"type": "media", "command": "next"}}]}}})";
}

// One tab called `name` with a page called "mine", a key, and a volume dial.
inline QByteArray mine(const QByteArray &name)
{
    return QByteArray(R"({"version": 1, "home": "mine", "themes": [{"name": ")") + name + R"(", "page": "mine", "color": "#336699"}],
        "pages": {"mine": {"keys": [{"key": 0, "label": "Next", "action": {"type": "media", "command": "next"}}]}},
        "dials": {"0": {"turn": {"type": "media", "command": "volume", "step": 7}}}})";
}

} // namespace themeoffersamples
