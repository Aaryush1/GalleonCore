// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <galleon/keyboard/Appearance.h>
#include <galleon/keyboard/ReactiveGlow.h>
#include <galleon/keyboard/Ripple.h>

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <optional>

namespace galleond {

// The choice "the keys glow under the fingers" (key-glow.json): whether it is on, and in which colour. The glow reads the key presses of the keyboard, so it is
// OFF unless the person made the choice, in Bosun, where its state is always shown (AGENTS.md, security and privacy by design, rule 5). One writer: Bosun writes
// it, galleond only reads it, and no program on the bus or the local endpoint can change it.
//
//   {"version":2,"allow":true,"colour":"#00c8ff","style":"glow","speed":300}
//
// "style" is "glow" (the key that went down glows and fades) or "ripple" (a ring spreads from it, Ripple.h) and "speed" is how fast the ring spreads, in
// millimetres per second (a whole number from 50 to 1000; it only matters for the ripple). Version 1, which has only the first three keys, is still read
// (a glow, at the default speed); Bosun writes version 2.
//
// Like every file read from disk it is untrusted: a bounded size, exactly the keys of its version, a true or false, a colour written as # and six hexadecimal
// digits, a style that is one of the two, a whole speed within its bounds, or nothing at all. A file that is missing, oversized or damaged means OFF (and the default colour): nothing is guessed from a part of it.
inline constexpr qint64 MaxKeyGlowAccessBytes = 256;

enum class KeyGlowStyle : std::uint8_t { Glow, Ripple };

struct KeyGlowChoice
{
    bool allow = false;
    galleon::keyboard::Rgb colour = galleon::keyboard::DefaultGlowColour;
    KeyGlowStyle style = KeyGlowStyle::Glow;
    int speed = 300; // millimetres per second, 50 to 1000 (RippleSettings)

    friend bool operator==(const KeyGlowChoice &, const KeyGlowChoice &) = default;
};

// "#rrggbb" for a colour (lower case), and back; nothing for anything that is not exactly that.
[[nodiscard]] QString keyGlowColourText(galleon::keyboard::Rgb colour);
[[nodiscard]] std::optional<galleon::keyboard::Rgb> parseKeyGlowColour(const QString &text);

[[nodiscard]] QByteArray encodeKeyGlowChoice(const KeyGlowChoice &choice);
[[nodiscard]] std::optional<KeyGlowChoice> parseKeyGlowChoice(const QByteArray &bytes, QString *why = nullptr);
// ~/.config/galleoncore/key-glow.json (the config folder of the platform).
[[nodiscard]] QString keyGlowAccessPath();
// Atomic (written aside, then renamed). False on failure.
[[nodiscard]] bool writeKeyGlowChoice(const QString &path, const KeyGlowChoice &choice);
// Nothing for a missing, unreadable, oversized or invalid file.
[[nodiscard]] std::optional<KeyGlowChoice> readKeyGlowChoice(const QString &path, QString *why = nullptr);
// What the daemon acts on: the choice of a good file, else off with the default colour.
[[nodiscard]] KeyGlowChoice keyGlowChoice(const QString &path);
// Whether the glow is on, from a good file; false for anything else.
[[nodiscard]] inline bool keyGlowAllowed(const QString &path) { return keyGlowChoice(path).allow; }

} // namespace galleond
