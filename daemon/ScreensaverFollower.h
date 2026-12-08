// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ScreensaverFollowAccess.h"
#include "ScreensaverLeds.h"

#include <galleon/keyboard/Appearance.h>

#include <QByteArray>
#include <QObject>

#include <cstdint>
#include <functional>
#include <vector>

namespace galleond {

class LightingController;

// The keyboard side of "the keyboard follows the screensaver" (docs/KEYS_FX.md): while the module plays its video, the colours of the image are shown on the keys
// through the lighting. It knows NOTHING of the Stream Deck side: pictures arrive through a slot (onFrame) and the start and the end of the screensaver through another
// (setScreensaverActive); Wiring.cpp is the only place that connects them to the screensaver (AGENTS.md, separation of the keyboard and the module).
//
// OFF unless the person chose it in Bosun (screensaver-follow.json, ScreensaverFollowAccess.h), and read again each time a screensaver starts. It acts only while the live
// lighting is on (LightingController::followColours does nothing otherwise: nothing is switched on for it), at most MaxSyncFramesPerSecond pictures a second, and it never
// reads or depends on a key press: the colours come from the image alone. The image is untrusted data (a decoder's output): zoneColours checks it. When the screensaver
// ends, or the lighting stops, the keyboard goes back to the appearance and the effect that were playing.
//
// Ownership and threads: all of it runs on the thread of the daemon (the one that owns the screensaver); `lighting` is not owned and must outlive this object. Nothing
// blocks: a picture is turned into colours in a few milliseconds, or dropped.
class ScreensaverFollower : public QObject
{
    Q_OBJECT

public:
    using ChoiceReader = std::function<ScreensaverFollowChoice()>;
    using Clock = std::function<double()>; // seconds on a steady clock

    ScreensaverFollower(LightingController &lighting, std::vector<galleon::keyboard::LedPosition> positions, ChoiceReader choice, std::uint32_t seed, Clock clock = steadyClock(),
                        QObject *parent = nullptr);

    [[nodiscard]] bool following() const { return m_on; }

    [[nodiscard]] static Clock steadyClock();

public Q_SLOTS:
    // The screensaver starts (true) or ends (false). Starting reads the choice again; ending gives the keys back at once.
    void setScreensaverActive(bool active);
    // One decoded picture of the module (RGB888, `width` x `height`). Dropped unless the following is on, the lighting is on and a picture is due.
    void onFrame(const QByteArray &rgb, int width, int height);

private:
    LightingController &m_lighting;
    std::vector<galleon::keyboard::LedPosition> m_positions;
    ChoiceReader m_choice;
    std::uint32_t m_seed;
    Clock m_clock;
    bool m_on = false;
    LedSmoother m_smoother;
    RateGate m_gate;
};

} // namespace galleond
