// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <galleon/keyboard/KeysFx.h>

#include <QString>
#include <QVariantMap>

#include <vector>

namespace bosun {

// What a keyboard effect looks like at one moment, as text and maps for the drawings of the window. Pure: they take the effect as an argument, read no file, ask no daemon and
// send nothing. The editor of an effect and the preview of a game profile both use them, so the two drawings cannot disagree about what an effect looks like.

// The colour of the effect at `seconds`, "#rrggbb" (the same function galleond plays: loops and ends are decided there).
[[nodiscard]] QString keysFxColourText(const galleon::keyboard::KeysFx &effect, double seconds);

// The colour of every LED of the keyboard for an effect with pictures: {"<led>": "#rrggbb"}. Empty when there are no pictures.
[[nodiscard]] QVariantMap keysFxLedColourMap(const galleon::keyboard::KeysFx &effect, const std::vector<galleon::keyboard::KeysFxLedColours> &pictures, double seconds);

} // namespace bosun
