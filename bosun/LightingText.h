// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

namespace bosun {

// The sentence galleond gives with the state of the live lighting ("Another program is using the keyboard's lighting...") is English
// source text: galleond has no catalog of its own. This gives it in the language of the window when it is one of the sentences of
// galleond (the end of one may be added to another); any other text is returned as it is. Pure but for the installed translators.
[[nodiscard]] QString translatedLightingDetail(const QString &detail);

} // namespace bosun
