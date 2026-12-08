// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ScreensaverFollowStore.h"

#include <utility>

namespace bosun {

ScreensaverFollowStore::ScreensaverFollowStore(QString path, QObject *parent) : QObject(parent), m_path(std::move(path))
{
    if (!m_path.isEmpty())
        m_choice = galleond::screensaverFollowChoice(m_path); // off and the default variation for a missing or damaged file
}

QString ScreensaverFollowStore::save()
{
    if (m_path.isEmpty())
        return {};
    return galleond::writeScreensaverFollowChoice(m_path, m_choice) ? QString() : tr("The choice could not be saved.");
}

QString ScreensaverFollowStore::setAllow(bool allow)
{
    if (allow == m_choice.allow)
        return {};
    m_choice.allow = allow;
    Q_EMIT changed();
    return save();
}

QString ScreensaverFollowStore::setVariation(int percent)
{
    if (percent < 0 || percent > galleond::MaxFollowVariationPercent)
        return tr("The variation is from 0 to 50 percent.");
    if (percent == m_choice.variation)
        return {};
    m_choice.variation = percent;
    Q_EMIT changed();
    return save();
}

} // namespace bosun
