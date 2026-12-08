// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <galleon/keyboard/Appearance.h>
#include <galleon/keyboard/KeysFx.h>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace galleond {

// The colours of the keyboard that follow the video of the module screensaver (docs/KEYS_FX.md, "The keyboard that follows the screensaver"). PURE: it takes the decoded image
// of the video and the places of the LEDs, and gives one colour per LED. It reads no file, opens no device, talks to no daemon and sends nothing; the part of galleond that
// plays it comes later. Nothing in it depends on a key press: the colours come from the image alone.
//
// The image comes from a video decoder, so it is UNTRUSTED data: the size is checked against the bytes before anything is read, and a frame that does not fit is refused, never
// read past its end. Three pieces, each tested alone:
//   zoneColours   the image, stretched over the box of the LEDs, gives each LED the average colour of the zone around it
//   LedSmoother   a slow glide towards the new colours (no flicker) and a slow, deterministic drift around them, so a loop is never exactly the same
//   RateGate      at most so many images a second reach the keyboard, whatever the frame rate of the video

inline constexpr int MaxFrameSide = 2048;          // pixels, each side of the image; a larger one is refused
inline constexpr double DefaultZoneRadiusMm = 14.0; // how far around an LED the image is looked at, in millimetres on the keyboard
inline constexpr double MaxSyncFramesPerSecond = 8.0; // what the live lighting draws a second today (the maximum the keyboard takes was not measured)

// An RGB888 image, row by row without padding, as the decoder gives it.
struct FrameView
{
    int width = 0;
    int height = 0;
    std::span<const std::uint8_t> rgb;
};

// One colour per LED of the live frame, in the order of the frame; LEDs with no place stay black. nullopt for an image that is empty, larger than MaxFrameSide, or whose bytes
// are not exactly width*height*3, and for no place at all. The image is stretched over the box that holds the places (the keyboard), from its left side to its right.
[[nodiscard]] std::optional<galleon::keyboard::KeysFxLedColours> zoneColours(const FrameView &frame, std::span<const galleon::keyboard::LedPosition> positions,
                                                                              double zoneRadiusMm = DefaultZoneRadiusMm);

struct SyncSettings
{
    double glideSeconds = 0.35;        // time to cover most of the way to a new colour; 0.05 to 10
    double variation = 0.15;           // how much each LED drifts around its colour, 0 (none) to 0.5
    double driftPeriodSeconds = 4.0;   // how long a drift takes to change direction; 0.5 to 60
    std::uint32_t seed = 1;            // the same seed gives the same drift
};

// Brings the colours of the LEDs to the target a little at a time and drifts them. Time is given by the caller (seconds on any steady clock), so it is tested without waiting.
class LedSmoother
{
public:
    explicit LedSmoother(SyncSettings settings = {});

    // The colours to show at `seconds` for this target. The first call (and the first after reset) shows the target itself. A time that is not a number, or that goes back, shows the
    // colours as they were and does not move the clock.
    [[nodiscard]] galleon::keyboard::KeysFxLedColours step(const galleon::keyboard::KeysFxLedColours &target, double seconds);
    void reset();
    [[nodiscard]] const SyncSettings &settings() const { return m_settings; }

private:
    SyncSettings m_settings;
    std::vector<double> m_state; // three values per LED, in the range 0 to 255
    std::optional<double> m_last;
    galleon::keyboard::KeysFxLedColours m_shown{};
};

// Lets at most `maxPerSecond` images through. A time that goes back (the clock was set) lets one through and starts again.
class RateGate
{
public:
    explicit RateGate(double maxPerSecond = MaxSyncFramesPerSecond);
    [[nodiscard]] bool due(double seconds);
    void reset();

private:
    double m_interval;
    std::optional<double> m_last;
};

} // namespace galleond
