// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ShownState.h"

#include <algorithm>

namespace bosun {

ShownState shownState(const ShownInputs &inputs)
{
    ShownState shown;
    // The same rules the window had in three places (DaemonStatus::lightingActive, the mode bar, the drawing of the keyboard tab).
    shown.lightingOn = inputs.lightingState != QStringLiteral("off");
    shown.keysShowDrawing = inputs.lightingState == QStringLiteral("holding");
    if (!shown.lightingOn)
        shown.source = KeyboardSource::CorsairMode;
    else
        shown.source = inputs.effectActive ? KeyboardSource::CustomEffect : KeyboardSource::Appearance;
    // The module stays on the last theme looked at, kept inside the list; a list with nothing in it shows nothing.
    if (inputs.themeCount > 0 && inputs.lastTheme >= 0)
        shown.themeIndex = std::min(inputs.lastTheme, inputs.themeCount - 1);
    return shown;
}

QString sourceName(KeyboardSource source)
{
    switch (source) {
    case KeyboardSource::CorsairMode:
        return QStringLiteral("corsair");
    case KeyboardSource::Appearance:
        return QStringLiteral("appearance");
    case KeyboardSource::CustomEffect:
        return QStringLiteral("effect");
    }
    return QStringLiteral("corsair");
}

} // namespace bosun
