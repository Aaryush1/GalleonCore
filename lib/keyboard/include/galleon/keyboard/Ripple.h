// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#pragma once

#include "galleon/keyboard/Appearance.h"
#include "galleon/keyboard/ReactiveGlow.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// The ripple: when a key is pressed, a ring leaves that key and spreads over the neighbouring keys, fading as it goes, like a stone dropped in a
// pond. This file is the PURE ENGINE only, the sister of ReactiveGlow.h: it reads no key press. Whoever detects presses (a separate component of
// galleond, off by default) calls RippleBoard::touch with the LED of the key at the moment it goes down. It computes, for each LED, how much of the
// wave is on it; drawing that over a frame is withGlow (ReactiveGlow.h), with the colour of the wave. Nothing is sent, saved or logged here, and the
// time is an argument.
//
// What the privacy rules make of this (AGENTS.md, "Security and privacy by design"), the same as for the glow:
//   - What the board keeps is the LED and the time of the last touch of at most MaxRipples keys, in memory, for at most MaxRippleSeconds. Nothing is
//     written anywhere, no sequence is kept (touching a LED again replaces its time), and there is no count, no rate and no history.
//   - It has NO reading function other than shares(), which gives the wave to draw for the frame inside galleond. That result is never exposed to
//     another program, never put in a journal and never given to a test capture (rule 8: a wave that starts at a key shows that key; the diagnostic
//     trace of the lighting is cut while this effect runs).
//   - It is BOUNDED: when the board is full the oldest touch is dropped, so a stuck key or a flood of events cannot grow it.
//   - A LED is a LED of the live frame (0 to 145); turning a key into its LED is the caller's (KeyIdentity and the key map). The distances come from
//     the measured positions of the LEDs, in millimetres (data/devices/galleon-100-sd-led-positions.json); a key whose LED has no position starts nothing.
namespace galleon::keyboard {

inline constexpr std::size_t MaxRipples = 8;
inline constexpr double MinRippleSpeed = 50.0;     // millimetres per second
inline constexpr double MaxRippleSpeed = 1000.0;
inline constexpr double MinRippleWidth = 10.0;     // millimetres, of the ring (the distance from its middle to where it fades out)
inline constexpr double MaxRippleWidth = 150.0;
inline constexpr double MinRippleSeconds = 0.3;
inline constexpr double MaxRippleSeconds = 3.0;
// The keyboard is written at about 20 images a second: the ring must not cross a LED between two images, so its width is at least twice what it
// travels in one image (speed / 10).
inline constexpr double RippleWidthPerSpeed = 0.1;

struct RippleSettings
{
    double speed = 300.0;   // how fast the ring spreads, in millimetres per second
    double width = 40.0;    // the half-width of the ring, in millimetres (about two keys)
    double duration = 1.2;  // seconds from the press to the end of the wave

    friend bool operator==(const RippleSettings &, const RippleSettings &) = default;
};

// Every value is a finite number within its bounds and the width is at least RippleWidthPerSpeed times the speed. Pure.
[[nodiscard]] bool isValidRippleSettings(const RippleSettings &settings);

// The settings of a wave that spreads at this speed, the width and the duration being those of the defaults unless the width has to grow to stay at
// least RippleWidthPerSpeed times the speed. A speed that is not a number or beyond its bounds gives the defaults. Always valid. Pure.
[[nodiscard]] RippleSettings rippleSettingsForSpeed(double speed);

// How much of the wave of ONE press is on a LED that is `distance` millimetres from the pressed key, `age` seconds after the press: 1 at the key at
// the moment of the press, then a ring at the radius speed x age whose strength falls with the age (the square of what is left of the time) and
// across its width (a raised cosine), 0 beyond the width and after the duration. An age that is negative or not a number counts as just pressed; a
// distance that is negative or not a number gives 0; settings that are not valid count as the defaults. Pure.
[[nodiscard]] double rippleShare(double distance, double age, const RippleSettings &settings);

class RippleBoard
{
public:
    // A key went down on `led` at `now`. Touching a LED again starts its wave anew; when MaxRipples are running and this one is new, the oldest is
    // dropped. False, and nothing changed, for a LED beyond the frame (146 or more) or a time that is not a number.
    bool touch(std::uint16_t led, double now);

    // Drops the waves that are over by `now` with this duration (settings that are not valid count as the defaults, so nothing is kept longer than
    // MaxRippleSeconds).
    void expire(double now, const RippleSettings &settings);

    // Forgets everything (the effect was switched off, the lighting stopped, the keyboard was given back).
    void clear();

    [[nodiscard]] bool empty() const { return m_touches.empty(); }
    [[nodiscard]] std::size_t size() const { return m_touches.size(); }

    // The wave to draw at `now` for the LEDs that have a position, by increasing LED, one entry per LED, only those with something on them. Several
    // waves on one LED add up as light does, 1 - (1 - a)(1 - b), never above 1. For the frame inside galleond only.
    [[nodiscard]] std::vector<LedShare> shares(std::span<const LedPosition> positions, double now, const RippleSettings &settings) const;

private:
    struct Touch
    {
        std::uint16_t led = 0;
        double time = 0;
    };
    std::vector<Touch> m_touches; // oldest first
};

} // namespace galleon::keyboard
