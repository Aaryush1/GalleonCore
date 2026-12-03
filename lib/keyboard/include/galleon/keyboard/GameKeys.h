// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include "galleon/keyboard/Appearance.h"
#include "galleon/keyboard/KeyIdentity.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// The keys that the game mode lights for one game ("in this game, light W A S D in orange"). This file is the PURE MODEL of that setting: the list
// of keys a person chose for a game, its validation, the "FPS" preset, and the LEDs it comes to through the key map of the keyboard. Nothing is read,
// sent, saved or logged here.
//
// What the privacy rules of AGENTS.md ("Security and privacy by design") make of this:
//   - It is a FIXED setting ("this game, these keys"), not a reaction: it says which keys to light, never which keys were pressed, and nothing here
//     reads a key press. Lighting the same keys for the whole game shows nothing about what is typed (rule 8 is about a light that follows a press).
//   - It is BOUNDED: at most MaxGameKeys keys per game (the signal board of one client holds that many), each named once, so that a configuration
//     file that was edited by hand or that is damaged cannot light the whole keyboard or grow without limit.
//   - Names are those of the PHYSICAL keys (KeyIdentity.h: "W" is the key that says Z on an AZERTY keyboard), the same as the signal tool, so one
//     setting suits every layout. A name that is not in the table is refused, never guessed.
namespace galleon::keyboard {

// The name of the client of the signal board under which galleond itself lights the keys of the game mode. Reserved: a program of the person must
// not use it, or it could take away or replace what the game mode lights (the check belongs to whoever takes the requests, see docs/KEYS_FX.md).
inline constexpr const char *GameSignalClient = "galleond-game";

inline constexpr int MaxGameKeys = 16;
// The colour until a person chooses another one (orange, as the examples of the signal tool).
inline constexpr Rgb DefaultGameColour{255, 120, 0};

struct GameKeys
{
    std::vector<std::string> keys; // names of PHYSICAL keys ("W", "Left Shift"), each key once
    Rgb colour = DefaultGameColour;

    friend bool operator==(const GameKeys &, const GameKeys &) = default;
};

// The "FPS" preset: the four keys of movement of a first-person game, the physical W, A, S and D. Always valid.
[[nodiscard]] std::vector<std::string> fpsKeys();

enum class GameKeysError : std::uint8_t {
    Ok,
    Empty,        // no key: a game with nothing to light has no setting at all
    TooMany,      // more than MaxGameKeys
    UnknownKey,   // a name that is not in the table of KeyIdentity.h
    DuplicateKey  // the same physical key twice (the capitals do not matter: "W" and "w" are one key)
};

struct GameKeysCheck
{
    GameKeysError error = GameKeysError::Ok;
    std::string key; // the name that was refused (UnknownKey, DuplicateKey), else empty
};

// Whether the setting can be used. The first problem found is the one given. Pure.
[[nodiscard]] GameKeysCheck check(const GameKeys &keys);

struct ResolvedGameKeys
{
    std::vector<std::uint16_t> leds;     // the LEDs to light, in the order of the keys, each once
    std::vector<std::string> unmeasured; // the keys whose LED is not known yet: they are left out, and said so
};

// The LEDs of the keys, one per key, through `ledForUsage` (the key map of the keyboard: nullopt for a key whose light has not been measured). A key
// that has no measured LED does not make the whole setting fail: it is reported in `unmeasured` and the others are lit. Two keys of one LED give that
// LED once. nullopt when the setting does not pass check(): nothing is lit then. Pure.
[[nodiscard]] std::optional<ResolvedGameKeys> resolveGameKeys(const GameKeys &keys,
                                                              const std::function<std::optional<std::uint16_t>(HidUsage)> &ledForUsage);

} // namespace galleon::keyboard
