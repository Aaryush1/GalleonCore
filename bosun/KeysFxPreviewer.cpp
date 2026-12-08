// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "KeysFxPreviewer.h"

#include "KeysFxSampling.h"

#include <KeysFxLibrary.h>
#include <LedPositions.h>

#include <algorithm>
#include <utility>

namespace bosun {

KeysFxPreviewer::KeysFxPreviewer(QString folder, QObject *parent)
    : QObject(parent)
    , m_folder(std::move(folder))
{
}

bool KeysFxPreviewer::usesTextures() const
{
    return m_effect && std::ranges::any_of(m_effect->keyframes, [](const auto &frame) { return !frame.texture.empty(); });
}

QString KeysFxPreviewer::show(const QString &file)
{
    if (file.isEmpty()) {
        clear();
        return {};
    }
    if (m_folder.isEmpty())
        return QStringLiteral("there is no folder for the effects here");
    galleon::keyboard::KeysFx loaded;
    if (const QString why = galleond::loadKeysFx(m_folder, file, &loaded); !why.isEmpty()) {
        clear(); // a refused file shows nothing, not the effect before it
        return why;
    }
    m_effect = std::move(loaded);
    m_file = file;
    m_looksFor = false;
    Q_EMIT changed();
    return {};
}

void KeysFxPreviewer::clear()
{
    if (!m_effect && m_file.isEmpty())
        return;
    m_effect.reset();
    m_file.clear();
    m_looksFor = false;
    Q_EMIT changed();
}

QString KeysFxPreviewer::colourAt(double seconds) const
{
    return m_effect ? keysFxColourText(*m_effect, seconds) : QStringLiteral("#000000");
}

QVariantMap KeysFxPreviewer::ledColoursAt(double seconds) const
{
    if (!m_effect || !usesTextures())
        return {};
    if (!m_looksFor) {
        m_looks = galleon::keyboard::keysFxLooks(*m_effect, galleond::builtInLedPositions());
        m_looksFor = true;
    }
    return m_looks ? keysFxLedColourMap(*m_effect, *m_looks, seconds) : QVariantMap{};
}

} // namespace bosun
