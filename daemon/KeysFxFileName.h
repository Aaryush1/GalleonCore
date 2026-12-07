// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QString>

namespace galleond {

// The one rule for the NAME of the file of an effect, kept apart from the library (KeysFxLibrary.h, which reads and writes files) so that the parsers of the
// configuration (the effect of a game, GameKeysConfig.h) can use it with Qt Core alone. Pure: no file is looked at.
inline constexpr const char *ActiveKeysFxFileName = "active.keys-fx";
inline constexpr int MaxKeysFxFileStemChars = 48; // the longest name before the extension

// `<letters, digits and hyphens>.keys-fx`, 1 to 48 characters before the extension, starting with a letter or a digit, and never the name of the active copy.
// A name that passes can never be, or hold, a path.
[[nodiscard]] bool isSafeKeysFxFileName(const QString &file);

} // namespace galleond
