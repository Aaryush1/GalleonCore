// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "KeysFxFileName.h"

#include <QRegularExpression>

namespace galleond {

bool isSafeKeysFxFileName(const QString &file)
{
    static const QRegularExpression pattern(QStringLiteral("\\A[a-z0-9][a-z0-9-]{0,%1}\\.keys-fx\\z").arg(MaxKeysFxFileStemChars - 1));
    return pattern.match(file).hasMatch() && file != QString::fromLatin1(ActiveKeysFxFileName);
}

} // namespace galleond
