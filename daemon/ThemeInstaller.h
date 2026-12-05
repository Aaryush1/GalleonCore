// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Installs a `.gctheme` file for the user: reads it, validates it completely
// (ThemePackage), works out the changes (ThemeInstallPlan), writes the pictures
// and then edits the pages file in one validated write (PagesEditor). The
// order matters: if the pages file cannot be changed, the pictures written for
// it are taken away again, so a failed install leaves nothing behind. A running
// galleond reads the new pages file by itself.
//
// Files: icons go in the folder of the pages file (where galleond looks for
// them); wallpapers go in `<wallpaperRoot>/<style>/`, the user's wallpaper
// folder. Both are written with the user's own permissions, never executable.

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace galleond {

struct ThemeInstallResult
{
    bool ok = false;
    QStringList errors;
    QStringList warnings; // the install went through, but...
    QString page;
    QString themeName;
    int themeIndex = -1; // the new tab's place, to show it
};

struct ThemeInstallOptions
{
    QString themeFile;
    QString pagesFile;
    QString wallpaperRoot;
    bool applyDials = false;
};

[[nodiscard]] ThemeInstallResult installTheme(const ThemeInstallOptions &options);

// The bytes of a theme file, read whole but only up to MaxZipArchiveBytes, and only from a regular file (never a folder, a device or a pipe). "" when done, else why not.
[[nodiscard]] QString readThemeArchive(const QString &path, QByteArray *bytes);

// What installing a theme would do, worked out without writing anything: the archive is read and validated in full and the install is planned against the pages file.
// `errors` says why not when it cannot be installed. The names are the ones the theme would get HERE (a taken page or tab name gets a number).
struct ThemePreview
{
    bool ok = false;
    QStringList errors;
    QStringList warnings; // an application that is not installed, for instance
    QString themeName;    // the tab it would become
    QString page;         // the page it would become
    QString author;
    QString license;
    QString description;
    int keys = 0;       // the keys of its page
    int pictures = 0;   // its key pictures
    int wallpapers = 0; // its screen pictures
    bool hasDials = false; // it says what the two dials do (installed only if asked)
    bool hasCredits = false;
};
[[nodiscard]] ThemePreview previewThemeBytes(const QByteArray &archive, const ThemeInstallOptions &options);

// installTheme for an archive that is already read (the bytes that were shown by previewThemeBytes are the ones installed). `options.themeFile` is not used.
[[nodiscard]] ThemeInstallResult installThemeBytes(const QByteArray &archive, const ThemeInstallOptions &options);

} // namespace galleond
