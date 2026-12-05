// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "KeysFxStore.h"

#include <KeysFxLibrary.h>

#include <QVariantMap>

namespace bosun {

KeysFxStore::KeysFxStore(QString folder, QObject *parent) : QObject(parent), m_folder(std::move(folder))
{
    refresh();
}

// NOLINTNEXTLINE(readability-convert-member-functions-to-static): the getter of a Q_PROPERTY (read from QML), which has to be a member
QStringList KeysFxStore::presetNames() const
{
    QStringList names;
    for (const auto &preset : galleond::keysFxPresets())
        names << QString::fromStdString(preset.name);
    return names;
}

void KeysFxStore::refresh()
{
    m_effects.clear();
    m_activeName.clear();
    if (!m_folder.isEmpty()) {
        for (const auto &entry : galleond::listKeysFxLibrary(m_folder)) {
            m_effects.push_back(QVariantMap{{QStringLiteral("file"), entry.file},
                                            {QStringLiteral("name"), entry.usable ? entry.name : entry.file},
                                            {QStringLiteral("usable"), entry.usable},
                                            {QStringLiteral("active"), entry.active},
                                            {QStringLiteral("why"), entry.why}});
            if (entry.active)
                m_activeName = entry.name;
        }
    }
    Q_EMIT changed();
}

QString KeysFxStore::use(const QString &file)
{
    if (m_folder.isEmpty())
        return QStringLiteral("there is no folder for the effects here");
    const QString why = galleond::useKeysFx(m_folder, file);
    refresh();
    return why;
}

QString KeysFxStore::stop()
{
    if (m_folder.isEmpty())
        return {};
    const QString why = galleond::stopKeysFx(m_folder);
    refresh();
    return why;
}

QString KeysFxStore::remove(const QString &file)
{
    if (m_folder.isEmpty())
        return {};
    const QString why = galleond::removeKeysFx(m_folder, file);
    refresh();
    return why;
}

QString KeysFxStore::addPreset(int index)
{
    const auto presets = galleond::keysFxPresets();
    if (index < 0 || index >= static_cast<int>(presets.size()))
        return QStringLiteral("this is not one of the effects that come with the program");
    if (m_folder.isEmpty())
        return QStringLiteral("there is no folder for the effects here");
    QString file;
    QString why = galleond::saveKeysFx(m_folder, presets[static_cast<std::size_t>(index)], &file);
    if (why.isEmpty())
        m_lastFile = file;
    refresh();
    return why;
}

QString KeysFxStore::create()
{
    if (m_folder.isEmpty())
        return QStringLiteral("there is no folder for the effects here");
    QString file;
    QString why = galleond::createKeysFx(m_folder, &file);
    if (why.isEmpty())
        m_lastFile = file;
    refresh();
    return why;
}

QString KeysFxStore::importFrom(const QString &path)
{
    if (m_folder.isEmpty())
        return QStringLiteral("there is no folder for the effects here");
    QString file;
    QString why = galleond::importKeysFx(m_folder, path, &file);
    if (why.isEmpty())
        m_lastFile = file;
    refresh();
    return why;
}

void KeysFxStore::offerFile(const QString &path)
{
    m_incoming.reset();
    m_incomingInfo.clear();
    if (m_folder.isEmpty()) {
        m_incomingInfo = {{QStringLiteral("error"), QStringLiteral("there is no folder for the effects here")}};
    } else {
        galleon::keyboard::KeysFx effect;
        const QString why = galleond::readKeysFxFile(path, &effect);
        if (!why.isEmpty()) {
            m_incomingInfo = {{QStringLiteral("error"), why}};
        } else {
            const std::string original = effect.name;
            effect.name = galleond::keysFxFreeName(m_folder, original);
            m_incomingInfo = {{QStringLiteral("name"), QString::fromStdString(effect.name)},
                              {QStringLiteral("taken"), effect.name != original},
                              {QStringLiteral("originalName"), QString::fromStdString(original)},
                              {QStringLiteral("savedAs"), galleond::keysFxFileNameFor(effect.name)},
                              {QStringLiteral("duration"), effect.duration},
                              {QStringLiteral("keyframes"), static_cast<int>(effect.keyframes.size())},
                              {QStringLiteral("pictures"), static_cast<int>(effect.textures.size())},
                              {QStringLiteral("loop"), effect.loop}};
            m_incoming = std::move(effect);
        }
    }
    Q_EMIT incomingChanged();
}

QString KeysFxStore::confirmIncoming()
{
    if (!m_incoming)
        return QStringLiteral("there is no effect waiting");
    QString file;
    QString why = m_folder.isEmpty() ? QStringLiteral("there is no folder for the effects here") : galleond::saveKeysFx(m_folder, *m_incoming, &file);
    if (!why.isEmpty())
        return why; // the offer stays, so that the reason is read next to it and the person can try again or cancel
    m_lastFile = file;
    m_incoming.reset();
    m_incomingInfo.clear();
    refresh();
    Q_EMIT incomingChanged();
    return {};
}

void KeysFxStore::dismissIncoming()
{
    if (!m_incoming && m_incomingInfo.isEmpty())
        return;
    m_incoming.reset();
    m_incomingInfo.clear();
    Q_EMIT incomingChanged();
}

QString KeysFxStore::exportTo(const QString &file, const QString &path)
{
    if (m_folder.isEmpty())
        return QStringLiteral("there is no folder for the effects here");
    return galleond::exportKeysFx(m_folder, file, path);
}

} // namespace bosun
