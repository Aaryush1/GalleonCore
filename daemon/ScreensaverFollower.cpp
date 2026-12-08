// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ScreensaverFollower.h"

#include "LightingController.h"

#include <chrono>
#include <utility>

namespace galleond {

ScreensaverFollower::Clock ScreensaverFollower::steadyClock()
{
    return [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
}

ScreensaverFollower::ScreensaverFollower(LightingController &lighting, std::vector<galleon::keyboard::LedPosition> positions, ChoiceReader choice, std::uint32_t seed, Clock clock,
                                         QObject *parent)
    : QObject(parent)
    , m_lighting(lighting)
    , m_positions(std::move(positions))
    , m_choice(std::move(choice))
    , m_seed(seed)
    , m_clock(std::move(clock))
{
}

void ScreensaverFollower::setScreensaverActive(bool active)
{
    if (!active) {
        if (m_on) {
            m_on = false;
            m_lighting.stopFollowing();
        }
        return;
    }
    const ScreensaverFollowChoice choice = m_choice ? m_choice() : ScreensaverFollowChoice{};
    if (!choice.allow) {
        m_on = false; // the person did not choose it: nothing is shown, whatever arrives
        return;
    }
    SyncSettings settings;
    settings.variation = choice.variation / 100.0;
    settings.seed = m_seed;
    m_smoother = LedSmoother(settings);
    m_gate.reset();
    m_on = true;
}

void ScreensaverFollower::onFrame(const QByteArray &rgb, int width, int height)
{
    if (!m_on)
        return;
    const double now = m_clock();
    if (!m_gate.due(now))
        return;
    // The bytes of a QByteArray are read as unsigned bytes; the size is the one of the same array, and zoneColours checks it against width and height.
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    const auto *bytes = reinterpret_cast<const std::uint8_t *>(rgb.constData());
    const FrameView frame{width, height, std::span<const std::uint8_t>(bytes, static_cast<std::size_t>(rgb.size()))};
    const auto colours = zoneColours(frame, m_positions);
    if (!colours)
        return; // a picture that does not fit is dropped (zoneColours checked it)
    static_cast<void>(m_lighting.followColours(m_smoother.step(*colours, now)));
}

} // namespace galleond
