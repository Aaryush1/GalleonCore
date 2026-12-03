// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <galleon/keyboard/KeysFx.h>

#include <QByteArray>
#include <QString>

#include <optional>

// Reading and writing a `*.keys-fx` file (docs/KEYS_FX.md), version 1. A file that comes from somebody else is UNTRUSTED data (AGENTS.md): it is checked
// in full, and one thing wrong REFUSES THE WHOLE FILE, with the reason: nothing is cleaned, corrected or half-read. Pure: the bytes are given, nothing is
// opened here, and nothing is logged.
//
// The file is JSON with exactly these keys (an extra key, a missing one, a string where a number goes, are all refusals):
//
//   { "format": "galleon-keys-fx", "version": 1, "name": "Ocean", "duration": 10, "loop": true,
//     "keyframes": [ {"at": 0, "colour": "#000040"}, {"at": 5, "colour": "#0000a0", "blend": "fade"} ],
//     "instructions": [ {"on": "keypress", "do": "glow", "colour": "#4080ff"},
//                       {"on": "keypress", "do": "ripple", "colour": "#80c0ff", "speed": 300, "width": 40, "duration": 1.2} ] }
//
// `blend` ("step", the default, or "fade") is how the colour leaves that keyframe. The limits of KeysFx.h apply to the file as a whole (size, 64 keyframes,
// 32 instructions, 60 seconds). The effect never learns which key was pressed: "on": "keypress" is the only trigger, and it carries nothing.
namespace galleond {

struct KeysFxRead
{
    std::optional<galleon::keyboard::KeysFx> effect; // nullopt when the file is refused
    QString why;                                     // for a person to read, empty when the file is accepted
};

[[nodiscard]] KeysFxRead readKeysFx(const QByteArray &bytes);

// The file of an effect that passes check(): what readKeysFx reads back as the same effect. Empty for an effect that does not pass.
[[nodiscard]] QByteArray encodeKeysFx(const galleon::keyboard::KeysFx &effect);

} // namespace galleond
