// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QVariantMap>

namespace bosun {

class BosunBackend;

// A theme that arrives as a file (a double click on a `.gctheme` file): read in full and validated, shown to the person, and installed only when they say yes. It is the
// same step for a theme as KeysFxStore::offerFile is for a keyboard effect, and it uses the install that the "Install a theme file" button uses (installThemeBytes), so a
// theme is no more trusted this way than that one: a zip archive of stored entries, checked in full, whose actions can do no harm by themselves (docs/THEME_FORMAT.md).
//
// The archive is kept in memory from the offer to the answer (at most MaxZipArchiveBytes, one offer at a time, dropped at the answer), and the bytes that were SHOWN are the
// ones installed, so a file replaced meanwhile changes nothing. The dial settings of a theme are applied only when the person asks (they are shared by every tab).
class ThemeOffer : public QObject
{
    Q_OBJECT
    // {} when nothing waits, else {name, page, author, license, description, keys, pictures, wallpapers, hasDials, hasCredits, warnings} for a theme that can be installed, or
    // {error} for a file that was refused (shown so that the person knows why nothing was added).
    Q_PROPERTY(QVariantMap incoming READ incoming NOTIFY incomingChanged)

public:
    explicit ThemeOffer(BosunBackend &backend, QObject *parent = nullptr);

    [[nodiscard]] QVariantMap incoming() const { return m_info; }

    // Reads and validates the file and shows it; nothing is installed. A later offer replaces the one that waits.
    Q_INVOKABLE void offerFile(const QString &path);
    // The person said yes: installs the theme that was shown, with its dial settings only when `applyDials`. The answer is the one of BosunBackend::importTheme ({ok, errors,
    // warnings, ...}); on success the offer is over, on failure it stays so that the reason can be read next to it.
    Q_INVOKABLE [[nodiscard]] QVariantMap confirm(bool applyDials);
    // The person said no (or the offer was only an error to read).
    Q_INVOKABLE void dismiss();

Q_SIGNALS:
    void incomingChanged();

private:
    BosunBackend &m_backend;
    QByteArray m_archive;
    QVariantMap m_info;
};

} // namespace bosun
