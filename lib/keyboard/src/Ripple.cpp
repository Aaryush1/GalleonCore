// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: LGPL-3.0-or-later

#include "galleon/keyboard/Ripple.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

namespace galleon::keyboard {
namespace {

bool inRange(double value, double low, double high)
{
    return std::isfinite(value) && value >= low && value <= high;
}

const LedPosition *positionOf(std::span<const LedPosition> positions, std::uint16_t led)
{
    const auto found = std::ranges::find_if(positions, [led](const LedPosition &position) { return position.led == led; });
    return found == positions.end() ? nullptr : &*found;
}

} // namespace

bool isValidRippleSettings(const RippleSettings &settings)
{
    return inRange(settings.speed, MinRippleSpeed, MaxRippleSpeed) && inRange(settings.width, MinRippleWidth, MaxRippleWidth)
        && inRange(settings.duration, MinRippleSeconds, MaxRippleSeconds) && settings.width >= RippleWidthPerSpeed * settings.speed;
}

RippleSettings rippleSettingsForSpeed(double speed)
{
    RippleSettings settings;
    if (!inRange(speed, MinRippleSpeed, MaxRippleSpeed))
        return settings;
    settings.speed = speed;
    settings.width = std::max(settings.width, RippleWidthPerSpeed * speed);
    return settings;
}

double rippleShare(double distance, double age, const RippleSettings &settings)
{
    const RippleSettings use = isValidRippleSettings(settings) ? settings : RippleSettings{};
    if (!std::isfinite(distance) || distance < 0)
        return 0.0;
    if (!std::isfinite(age) || age < 0)
        age = 0.0;
    if (age >= use.duration)
        return 0.0;
    const double offRing = std::fabs(distance - use.speed * age);
    if (offRing >= use.width)
        return 0.0;
    const double across = 0.5 * (1.0 + std::cos(std::numbers::pi * offRing / use.width));
    const double left = 1.0 - age / use.duration;
    return across * left * left;
}

bool RippleBoard::touch(std::uint16_t led, double now)
{
    if (led >= LiveLedCount || !std::isfinite(now))
        return false;
    std::erase_if(m_touches, [led](const Touch &touch) { return touch.led == led; });
    if (m_touches.size() >= MaxRipples)
        m_touches.erase(m_touches.begin());
    m_touches.push_back({led, now});
    return true;
}

void RippleBoard::expire(double now, const RippleSettings &settings)
{
    const double duration = isValidRippleSettings(settings) ? settings.duration : RippleSettings{}.duration;
    std::erase_if(m_touches, [&](const Touch &touch) { return now - touch.time >= duration; });
}

void RippleBoard::clear()
{
    m_touches.clear();
}

std::vector<LedShare> RippleBoard::shares(std::span<const LedPosition> positions, double now, const RippleSettings &settings) const
{
    struct Source
    {
        double x = 0;
        double y = 0;
        double age = 0;
    };
    std::vector<Source> sources;
    sources.reserve(m_touches.size());
    for (const Touch &touch : m_touches) {
        if (const LedPosition *at = positionOf(positions, touch.led))
            sources.push_back({at->x, at->y, now - touch.time});
    }
    std::vector<LedShare> wave;
    if (sources.empty())
        return wave;
    for (const LedPosition &position : positions) {
        if (position.led >= LiveLedCount)
            continue;
        double rest = 1.0; // what is left of the dark after every wave: waves add up as light does
        for (const Source &source : sources)
            rest *= 1.0 - rippleShare(std::hypot(position.x - source.x, position.y - source.y), source.age, settings);
        const double share = 1.0 - rest;
        if (share > 0)
            wave.push_back({position.led, std::clamp(share, 0.0, 1.0)});
    }
    std::ranges::sort(wave, [](const LedShare &a, const LedShare &b) { return a.led < b.led; });
    return wave;
}

} // namespace galleon::keyboard
