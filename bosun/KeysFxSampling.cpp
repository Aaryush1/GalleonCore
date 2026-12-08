// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "KeysFxSampling.h"

#include <GameKeysConfig.h>
#include <LedPositions.h>

namespace bosun {

QString keysFxColourText(const galleon::keyboard::KeysFx &effect, double seconds)
{
    return galleond::gameColourText(galleon::keyboard::keysFxColourAt(effect, seconds));
}

QVariantMap keysFxLedColourMap(const galleon::keyboard::KeysFx &effect, const std::vector<galleon::keyboard::KeysFxLedColours> &pictures, double seconds)
{
    QVariantMap colours;
    if (pictures.empty())
        return colours;
    const auto at = galleon::keyboard::keysFxLedColoursAt(effect, pictures, seconds);
    for (const auto &position : galleond::builtInLedPositions()) {
        if (position.led >= at.size())
            continue;
        colours.insert(QString::number(position.led), galleond::gameColourText(at.at(position.led)));
    }
    return colours;
}

} // namespace bosun
