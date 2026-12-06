// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later
#include "PackageIdentity.h"

#include <QtGlobal>

#ifdef Q_OS_WIN
#include <Windows.h>
#include <appmodel.h>
#endif

namespace bosun {
bool packageErrorMeansPackaged(long code)
{
    constexpr long InsufficientBuffer = 122; // ERROR_INSUFFICIENT_BUFFER
    return code == 0 || code == InsufficientBuffer;
}

bool runsInWindowsPackage()
{
#ifdef Q_OS_WIN
    UINT32 length = 0;
    return packageErrorMeansPackaged(GetCurrentPackageFullName(&length, nullptr));
#else
    return false;
#endif
}
} // namespace bosun
