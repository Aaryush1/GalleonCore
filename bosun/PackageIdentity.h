// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

namespace bosun {
// Windows only: whether this process has a package identity, that is, runs from the MSIX package (tools/packaging/windows/msix).
// Windows, not Bosun, updates such an installation (the Microsoft Store, or the person who sideloaded it), and a classic
// installation has no identity. Other systems: always false (a native package is detected by PackageUpdates).
[[nodiscard]] bool runsInWindowsPackage();

// The decision alone, so that it is tested without Windows: the answer of GetCurrentPackageFullName.
// APPMODEL_ERROR_NO_PACKAGE (15700) is "no identity". Success (0) and "buffer too small" (122, the call is made with an empty
// buffer) mean an identity exists. Any other code is unknown, and unknown is not an identity: Bosun keeps its own update check.
[[nodiscard]] bool packageErrorMeansPackaged(long code);
} // namespace bosun
