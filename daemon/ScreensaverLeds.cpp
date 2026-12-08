// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ScreensaverLeds.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace galleond {

namespace {

using galleon::keyboard::KeysFxLedColours;
using galleon::keyboard::LedPosition;
using galleon::keyboard::Rgb;

struct Box
{
    double minX = 0;
    double maxX = 0;
    double minY = 0;
    double maxY = 0;
};

Box boxOf(std::span<const LedPosition> positions)
{
    Box box{positions.front().x, positions.front().x, positions.front().y, positions.front().y};
    for (const LedPosition &p : positions) {
        box.minX = std::min(box.minX, p.x);
        box.maxX = std::max(box.maxX, p.x);
        box.minY = std::min(box.minY, p.y);
        box.maxY = std::max(box.maxY, p.y);
    }
    return box;
}

// Where a place is in the image, 0 to size - 1; the middle when the places have no extent on that side.
double stretch(double value, double low, double high, int size)
{
    const double span = high - low;
    if (!(span > 0.0))
        return (size - 1) / 2.0;
    return std::clamp((value - low) / span, 0.0, 1.0) * (size - 1);
}

Rgb averageAround(const FrameView &frame, double cx, double cy, double rx, double ry)
{
    const int x0 = std::clamp(static_cast<int>(std::floor(cx - rx)), 0, frame.width - 1);
    const int x1 = std::clamp(static_cast<int>(std::ceil(cx + rx)), 0, frame.width - 1);
    const int y0 = std::clamp(static_cast<int>(std::floor(cy - ry)), 0, frame.height - 1);
    const int y1 = std::clamp(static_cast<int>(std::ceil(cy + ry)), 0, frame.height - 1);
    std::uint64_t red = 0;
    std::uint64_t green = 0;
    std::uint64_t blue = 0;
    std::uint64_t count = 0;
    for (int y = y0; y <= y1; ++y) {
        const std::size_t row = static_cast<std::size_t>(y) * static_cast<std::size_t>(frame.width) * 3U;
        for (int x = x0; x <= x1; ++x) {
            const std::size_t at = row + static_cast<std::size_t>(x) * 3U;
            red += frame.rgb[at];
            green += frame.rgb[at + 1];
            blue += frame.rgb[at + 2];
            ++count;
        }
    }
    if (count == 0)
        return {};
    return Rgb{static_cast<std::uint8_t>(red / count), static_cast<std::uint8_t>(green / count), static_cast<std::uint8_t>(blue / count)};
}

// A number in [-1, 1] that depends only on the LED, the step of the drift and the seed.
double hashed(std::uint32_t seed, std::uint32_t led, std::int64_t step)
{
    std::uint64_t z = (static_cast<std::uint64_t>(seed) << 32) ^ (static_cast<std::uint64_t>(led) << 20) ^ static_cast<std::uint64_t>(step);
    z += 0x9E3779B97F4A7C15ULL;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    z ^= z >> 31;
    return (static_cast<double>(z >> 11) / 9007199254740992.0) * 2.0 - 1.0; // 53 bits
}

// A smooth drift in [-1, 1]: two hashed values, joined by a smooth step.
double drift(std::uint32_t seed, std::uint32_t led, double seconds, double period)
{
    const double position = seconds / period;
    const double whole = std::floor(position);
    const double fraction = position - whole;
    const double smooth = fraction * fraction * (3.0 - 2.0 * fraction);
    const auto step = static_cast<std::int64_t>(whole);
    return hashed(seed, led, step) * (1.0 - smooth) + hashed(seed, led, step + 1) * smooth;
}

std::uint8_t channel(double value)
{
    return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0, 255.0)));
}

SyncSettings clamped(SyncSettings settings)
{
    const auto fit = [](double value, double low, double high, double fallback) { return std::isfinite(value) ? std::clamp(value, low, high) : fallback; };
    settings.glideSeconds = fit(settings.glideSeconds, 0.05, 10.0, 0.35);
    settings.variation = fit(settings.variation, 0.0, 0.5, 0.15);
    settings.driftPeriodSeconds = fit(settings.driftPeriodSeconds, 0.5, 60.0, 4.0);
    return settings;
}

} // namespace

std::optional<KeysFxLedColours> zoneColours(const FrameView &frame, std::span<const LedPosition> positions, double zoneRadiusMm)
{
    if (positions.empty() || frame.width <= 0 || frame.height <= 0 || frame.width > MaxFrameSide || frame.height > MaxFrameSide)
        return std::nullopt;
    const std::size_t wanted = static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height) * 3U;
    if (frame.rgb.size() != wanted)
        return std::nullopt;
    const double radius = std::isfinite(zoneRadiusMm) ? std::clamp(zoneRadiusMm, 1.0, 200.0) : DefaultZoneRadiusMm;
    const Box box = boxOf(positions);
    // How many pixels a millimetre is, on each side (the image is stretched over the keyboard).
    const double spanX = box.maxX - box.minX;
    const double spanY = box.maxY - box.minY;
    const double rx = spanX > 0.0 ? std::max(1.0, radius / spanX * frame.width) : frame.width;
    const double ry = spanY > 0.0 ? std::max(1.0, radius / spanY * frame.height) : frame.height;
    KeysFxLedColours colours{};
    for (const LedPosition &p : positions) {
        if (p.led >= colours.size())
            continue;
        const double cx = stretch(p.x, box.minX, box.maxX, frame.width);
        const double cy = stretch(p.y, box.minY, box.maxY, frame.height);
        colours.at(p.led) = averageAround(frame, cx, cy, rx, ry);
    }
    return colours;
}

LedSmoother::LedSmoother(SyncSettings settings)
    : m_settings(clamped(settings))
    , m_state(galleon::keyboard::LiveLedCount * 3U, 0.0)
{
}

void LedSmoother::reset()
{
    m_last.reset();
    std::ranges::fill(m_state, 0.0);
    m_shown = {};
}

KeysFxLedColours LedSmoother::step(const KeysFxLedColours &target, double seconds)
{
    if (!std::isfinite(seconds) || (m_last && seconds < *m_last))
        return m_shown;
    const bool first = !m_last;
    const double elapsed = first ? 0.0 : std::min(seconds - *m_last, 5.0);
    const double alpha = first ? 1.0 : 1.0 - std::exp(-elapsed / m_settings.glideSeconds);
    m_last = seconds;
    for (std::size_t led = 0; led < target.size(); ++led) {
        const std::array<double, 3> goal{static_cast<double>(target.at(led).red), static_cast<double>(target.at(led).green), static_cast<double>(target.at(led).blue)};
        for (std::size_t c = 0; c < 3; ++c) {
            double &value = m_state.at(led * 3U + c);
            value += (goal.at(c) - value) * alpha;
        }
        const double wobble = 1.0 + m_settings.variation * drift(m_settings.seed, static_cast<std::uint32_t>(led), seconds, m_settings.driftPeriodSeconds);
        m_shown.at(led) = Rgb{channel(m_state.at(led * 3U) * wobble), channel(m_state.at(led * 3U + 1) * wobble), channel(m_state.at(led * 3U + 2) * wobble)};
    }
    return m_shown;
}

RateGate::RateGate(double maxPerSecond)
    : m_interval(1.0 / (std::isfinite(maxPerSecond) ? std::clamp(maxPerSecond, 0.1, 30.0) : MaxSyncFramesPerSecond))
{
}

void RateGate::reset()
{
    m_last.reset();
}

bool RateGate::due(double seconds)
{
    if (!std::isfinite(seconds))
        return false;
    if (m_last && seconds >= *m_last && seconds - *m_last < m_interval)
        return false;
    m_last = seconds; // also when the clock went back: start again from here
    return true;
}

} // namespace galleond
