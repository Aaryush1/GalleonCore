// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <galleon/keyboard/GameKeys.h>

#include <QString>

#include <functional>
#include <optional>

namespace galleond {

// Lights the keys of a game for as long as it runs (game mode, docs/KEYS_FX.md), through the signal board under the reserved client name
// galleon::keyboard::GameSignalClient. It knows nothing of the screen, the games or the keyboard: it is given what to light (`show`) and two functions
// that do the lighting, so it is tested alone and the one place that joins it to the rest is Wiring.cpp.
//
// Privacy (AGENTS.md, rules 1 to 8): the keys are a FIXED setting of the person for one game; nothing here reads, keeps or logs a key press, and nothing is
// logged about which keys are lit. Only the last thing asked for is kept, to say "nothing changed" and to ask again when the lighting comes back.
class GameKeysLighting
{
public:
    // Lights one key; returns "" when accepted, else why not (e.g. the lighting is off), which is not an error here.
    using Light = std::function<QString(const QString &key, int red, int green, int blue)>;
    // Takes away everything this client lit.
    using Clear = std::function<void()>;

    GameKeysLighting(Light light, Clear clear);

    // `keys` is what the running game wants lit; nullopt when no game runs or it has no keys. Does nothing when it is what is already shown.
    void show(const std::optional<galleon::keyboard::GameKeys> &keys);
    // The lighting was switched on (it lets the signals go when it stops): shows again what is wanted. Does nothing when nothing is wanted.
    void showAgain();

private:
    void apply();

    Light m_light;
    Clear m_clear;
    std::optional<galleon::keyboard::GameKeys> m_wanted;
};

} // namespace galleond
