// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ThemeInstaller.h"

#include "DesktopEntries.h"
#include "WellKnownApps.h"
#include "InitialPages.h"
#include "PagesConfig.h"
#include "PagesEditor.h"
#include "ThemeInstallPlan.h"
#include "ThemePackage.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace galleond {

namespace {

ThemeInstallResult failure(const QStringList &errors)
{
    ThemeInstallResult result;
    result.errors = errors;
    return result;
}

PagesConfig currentConfig(const QString &pagesFile)
{
    QByteArray bytes;
    QFile in(pagesFile);
    if (in.open(QIODevice::ReadOnly))
        bytes = in.read(MaxPagesFileBytes + 1);
    else
        bytes = preparePagesJson(initialPagesJson());
    const PagesParseResult parsed = parsePagesConfig(bytes);
    return parsed.config.value_or(PagesConfig{});
}

// The application a reference of a theme stands for on this machine. On Windows, a theme exported on Linux before an
// application had a portable id names it by its desktop file ID: that is never read as a file there, but at install it is
// taken for the application of the table it is one of the IDs of, and found by its executable like the portable id. What is
// stored is the path found here, once; nothing is searched later.
DesktopApp lookupForInstall(const QString &id)
{
#ifdef Q_OS_WIN
    if (DesktopEntries::isPlainDesktopId(id)) {
        if (const WellKnownApp *known = WellKnownApps::findByLinuxDesktopId(id))
            return DesktopEntries::lookup(known->id);
    }
#endif
    return DesktopEntries::lookup(id);
}

ThemeInstallContext contextFor(const ThemeInstallOptions &options)
{
    const PagesConfig config = currentConfig(options.pagesFile);
    ThemeInstallContext context;
    context.existingPages = config.pages.keys();
    for (const Theme &theme : config.themes)
        context.existingThemeNames.push_back(theme.name);
    context.existingThemeCount = static_cast<int>(config.themes.size());
    context.existingIconFiles = QDir(QFileInfo(options.pagesFile).absolutePath()).entryList(QDir::Files);
    context.existingWallpaperStyles = QDir(options.wallpaperRoot).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    context.resolveDesktop = [](const QString &id) -> QString {
        const DesktopApp app = lookupForInstall(id);
        return app.isValid() ? app.id : QString();
    };
    context.applyDials = options.applyDials;
    return context;
}

// Creates a new file and never replaces one: NewOnly makes the open itself fail when the path exists
// (whatever the case on a case-insensitive volume), with no gap between a check and the write in which
// another process could create it. A file that is only partly written is removed, so a failed install
// takes away only what it made.
bool writeFile(const QString &path, const QByteArray &data, QString &problem)
{
    QFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        problem = out.exists() ? QStringLiteral("%1 already exists: it is not replaced").arg(path)
                               : QStringLiteral("cannot write %1: %2").arg(path, out.errorString());
        return false;
    }
    const bool written = out.write(data) == data.size()
        && out.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther) && out.flush();
    out.close();
    if (!written || out.error() != QFileDevice::NoError) {
        QFile::remove(path); // ours: the open created it
        problem = QStringLiteral("cannot write %1: %2").arg(path, out.errorString());
        return false;
    }
    return true;
}

// Writes the pictures of a plan; `written` lists the paths made, to take away on failure.
bool writePictures(const ThemeInstallPlan &plan, const ThemeInstallOptions &options, QStringList &written, QString &problem)
{
    const QString iconFolder = QFileInfo(options.pagesFile).absolutePath();
    QDir().mkpath(iconFolder);
    for (const ZipEntry &icon : plan.iconFiles) {
        const QString path = QDir(iconFolder).filePath(icon.name);
        if (!writeFile(path, icon.data, problem))
            return false;
        written.push_back(path);
    }
    if (plan.wallpaperFiles.empty())
        return true;
    const QString folder = QDir(options.wallpaperRoot).filePath(plan.wallpaperStyle);
    QDir().mkpath(folder);
    for (const ZipEntry &wallpaper : plan.wallpaperFiles) {
        const QString path = QDir(folder).filePath(wallpaper.name);
        if (!writeFile(path, wallpaper.data, problem))
            return false;
        written.push_back(path);
    }
    return true;
}

void takeAway(const QStringList &paths, const ThemeInstallPlan &plan, const ThemeInstallOptions &options)
{
    for (const QString &path : paths)
        QFile::remove(path);
    if (!plan.wallpaperStyle.isEmpty())
        QDir(options.wallpaperRoot).rmdir(plan.wallpaperStyle); // only if empty
}

} // namespace

QString readThemeArchive(const QString &path, QByteArray *bytes)
{
    const QFileInfo info(path);
    if (!info.isFile())
        return QStringLiteral("%1 is not a file").arg(path);
    if (info.size() > MaxZipArchiveBytes)
        return QStringLiteral("the file is larger than %1 MiB").arg(MaxZipArchiveBytes / ZipMiB);
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly))
        return QStringLiteral("cannot read %1: %2").arg(path, in.errorString());
    if (bytes != nullptr)
        *bytes = in.read(MaxZipArchiveBytes + 1);
    return {};
}

ThemePreview previewThemeBytes(const QByteArray &archive, const ThemeInstallOptions &options)
{
    ThemePreview preview;
    const ThemeParseResult parsed = parseThemePackage(archive);
    if (!parsed.package) {
        preview.errors = parsed.errors;
        return preview;
    }
    const ThemePackage &package = *parsed.package;
    const ThemeInstallPlan plan = planThemeInstall(package, contextFor(options));
    if (!plan.ok()) {
        preview.errors = plan.errors;
        return preview;
    }
    preview.ok = true;
    preview.warnings = plan.warnings;
    preview.themeName = plan.themeName;
    preview.page = plan.page;
    preview.author = package.meta.author;
    preview.license = package.meta.license;
    preview.description = package.meta.description;
    preview.keys = static_cast<int>(package.keysJson.size());
    preview.pictures = static_cast<int>(package.icons.size());
    preview.wallpapers = static_cast<int>(package.wallpapers.size());
    preview.hasDials = !package.dialsJson.isEmpty();
    preview.hasCredits = !package.meta.credits.isEmpty();
    return preview;
}

ThemeInstallResult installThemeBytes(const QByteArray &archive, const ThemeInstallOptions &options)
{
    QString problem;
    const ThemeParseResult parsed = parseThemePackage(archive);
    if (!parsed.package)
        return failure(parsed.errors);

    const ThemeInstallPlan plan = planThemeInstall(*parsed.package, contextFor(options));
    if (!plan.ok())
        return failure(plan.errors);

    QStringList written;
    if (!writePictures(plan, options, written, problem)) {
        takeAway(written, plan, options);
        return failure({problem});
    }
    int themeIndex = -1;
    const EditResult edited = PagesEditor::installTheme(options.pagesFile, plan, themeIndex);
    if (!edited.ok) {
        takeAway(written, plan, options);
        return failure(edited.errors);
    }
    ThemeInstallResult result;
    result.ok = true;
    result.warnings = plan.warnings;
    result.page = plan.page;
    result.themeName = plan.themeName;
    result.themeIndex = themeIndex;
    return result;
}

ThemeInstallResult installTheme(const ThemeInstallOptions &options)
{
    QByteArray bytes;
    if (const QString problem = readThemeArchive(options.themeFile, &bytes); !problem.isEmpty())
        return failure({problem});
    return installThemeBytes(bytes, options);
}

} // namespace galleond
