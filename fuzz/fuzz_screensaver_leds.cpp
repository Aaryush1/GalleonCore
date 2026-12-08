// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include <ScreensaverLeds.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

// The image of a video comes from a decoder: no size and no bytes may make zoneColours read past the end or crash, an image that does not fit its size is refused, and the glide and the
// drift always give colours (never a read outside the lists), whatever the times and the settings.
// Run: ./fuzz_screensaver_leds -max_total_time=60
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size)
{
    using namespace galleond;
    constexpr std::size_t header = 8;
    if (size < header)
        return 0;
    std::int16_t width = 0;
    std::int16_t height = 0;
    std::memcpy(&width, data, sizeof width);
    std::memcpy(&height, data + 2, sizeof height);
    const std::uint8_t zone = data[4];
    // The places of a keyboard-like grid; the image decides everything else.
    std::vector<galleon::keyboard::LedPosition> positions;
    for (std::uint16_t led = 0; led < 100; ++led)
        positions.push_back({led, static_cast<double>(led % 20) * 20.0, static_cast<double>(led / 20) * 20.0});
    const std::span<const std::uint8_t> bytes(data + header, size - header);
    const FrameView frame{width, height, bytes};
    const auto colours = zoneColours(frame, positions, static_cast<double>(zone));
    const bool fits = width > 0 && height > 0 && width <= MaxFrameSide && height <= MaxFrameSide && bytes.size() == static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3U;
    if (colours.has_value() != fits)
        __builtin_trap(); // accepted an image that does not fit, or refused one that does
    if (!colours)
        return 0;
    SyncSettings settings;
    settings.glideSeconds = data[5] / 10.0 - 1.0;
    settings.variation = data[6] / 100.0 - 0.2;
    settings.driftPeriodSeconds = data[7] / 4.0 - 1.0;
    settings.seed = data[0];
    LedSmoother smoother(settings);
    RateGate gate(static_cast<double>(data[4]) / 5.0 - 2.0);
    for (const double seconds : {0.0, 0.1, 0.5, 3.0, 1.0e9, -5.0, std::nan(""), 1.0e300, 7.0}) {
        static_cast<void>(smoother.step(*colours, seconds));
        static_cast<void>(gate.due(seconds));
    }
    return 0;
}
