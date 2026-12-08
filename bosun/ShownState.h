// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

#include <cstdint>

namespace bosun {

// What the keyboard and the module really show now: ONE answer for every drawing of the window (the single source of truth of the effects, see
// docs/KEYS_FX.md, "One state for every drawing"). Pure: it takes what the window knows as arguments, reads no file, asks no daemon and sends nothing.
// The preview of a game profile will be a separate thing next to it, never written into it: a preview must never be taken for the real state.

// Who drives the keys of the keyboard now.
enum class KeyboardSource : std::uint8_t {
    CorsairMode,  // the live lighting is off: the keyboard shows what its own firmware (Web Hub) says
    Appearance,   // the live lighting is on and no custom effect is played: the colours chosen in Bosun
    CustomEffect, // the live lighting is on and a `.keys-fx` effect is played
};

struct ShownInputs
{
    QString lightingState;   // "off", "starting", "listening", "taking", "holding", "yielded" or anything else galleond may say (DaemonStatus.h)
    bool effectActive = false; // a custom effect is chosen (the library's active one)
    int themeCount = 0;      // how many themes (tabs) the pages file has
    int lastTheme = 0;       // the last theme looked at, an index into the themes
};

struct ShownState
{
    KeyboardSource source = KeyboardSource::CorsairMode;
    bool lightingOn = false;   // galleond has taken the lighting, in any phase
    bool keysShowDrawing = false; // true only while galleond really HOLDS the keys: otherwise a drawing is a preview of what they will show
    int themeIndex = -1;       // the theme the module shows, an index into the themes; -1 when there is none
};

// Anything that is not a known "off" counts as on, like DaemonStatus::lightingActive: an unknown word never claims the firmware drives the keys.
[[nodiscard]] ShownState shownState(const ShownInputs &inputs);

// The name of a source as QML reads it ("corsair", "appearance", "effect").
[[nodiscard]] QString sourceName(KeyboardSource source);

} // namespace bosun
