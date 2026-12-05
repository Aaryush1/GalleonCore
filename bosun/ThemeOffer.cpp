// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ThemeOffer.h"

#include "BosunBackend.h"

#include <ThemeInstaller.h>

namespace bosun {

ThemeOffer::ThemeOffer(BosunBackend &backend, QObject *parent) : QObject(parent), m_backend(backend) {}

void ThemeOffer::offerFile(const QString &path)
{
    m_archive.clear();
    m_info.clear();
    QByteArray archive;
    QString why = galleond::readThemeArchive(path, &archive);
    galleond::ThemePreview preview;
    if (why.isEmpty()) {
        preview = m_backend.previewThemeBytes(archive);
        if (!preview.ok)
            why = preview.errors.mid(0, 3).join(QStringLiteral(" · "));
    }
    if (!why.isEmpty()) {
        m_info = {{QStringLiteral("error"), why}};
    } else {
        m_archive = std::move(archive);
        m_info = {{QStringLiteral("name"), preview.themeName},
                  {QStringLiteral("page"), preview.page},
                  {QStringLiteral("author"), preview.author},
                  {QStringLiteral("license"), preview.license},
                  {QStringLiteral("description"), preview.description},
                  {QStringLiteral("keys"), preview.keys},
                  {QStringLiteral("pictures"), preview.pictures},
                  {QStringLiteral("wallpapers"), preview.wallpapers},
                  {QStringLiteral("hasDials"), preview.hasDials},
                  {QStringLiteral("hasCredits"), preview.hasCredits},
                  {QStringLiteral("warnings"), preview.warnings}};
    }
    Q_EMIT incomingChanged();
}

QVariantMap ThemeOffer::confirm(bool applyDials)
{
    if (m_archive.isEmpty())
        return {{QStringLiteral("ok"), false}, {QStringLiteral("errors"), QStringList{tr("There is no theme waiting.")}}};
    const QVariantMap answer = m_backend.importThemeBytes(m_archive, applyDials);
    if (answer.value(QStringLiteral("ok")).toBool())
        dismiss();
    return answer;
}

void ThemeOffer::dismiss()
{
    if (m_archive.isEmpty() && m_info.isEmpty())
        return;
    m_archive.clear();
    m_info.clear();
    Q_EMIT incomingChanged();
}

} // namespace bosun
