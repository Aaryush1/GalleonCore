// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "KeysFxApplier.h"

#include "KeysFxFile.h"
#include "LightingController.h"

#include <QDebug>
#include <QFile>
#include <QStandardPaths>

#include <utility>

namespace galleond {

QString activeKeysFxPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/galleoncore/keys-fx/active.keys-fx");
}

KeysFxApplier::KeysFxApplier(LightingController &controller, QString path, QObject *parent)
    : QObject(parent), m_controller(controller), m_path(std::move(path)), m_watcher(m_path)
{
    connect(&controller, &LightingController::activeChanged, this, &KeysFxApplier::onActiveChanged);
    connect(&m_watcher, &ReplacedFileWatcher::maybeChanged, this, &KeysFxApplier::onFileMaybeChanged);
}

bool KeysFxApplier::applyFile(bool *missing)
{
    *missing = false;
    QFile file(m_path);
    if (!file.open(QIODevice::ReadOnly)) {
        *missing = !file.exists();
        if (!*missing)
            qWarning().noquote() << "galleond: lighting: the keys effect file cannot be opened";
        return false;
    }
    // One byte more than the limit: a longer file is refused by the reader, never read in full.
    const auto read = readKeysFx(file.read(static_cast<qint64>(galleon::keyboard::MaxKeysFxFileBytes) + 1));
    if (!read.effect) {
        qWarning().noquote() << "galleond: lighting: the keys effect file is not used:" << read.why;
        return false;
    }
    const bool applied = m_controller.setKeysFx(read.effect);
    // The name is plain ASCII chosen by the effect's author (KeysFx.h); nothing about keys is involved.
    qInfo().noquote() << QStringLiteral("galleond: lighting: the keys effect file was read: \"%1\", %2 keyframes, %3 instructions (%4)")
                             .arg(QString::fromStdString(read.effect->name))
                             .arg(read.effect->keyframes.size())
                             .arg(read.effect->instructions.size())
                             .arg(applied ? QStringLiteral("applied") : QStringLiteral("refused"));
    return applied;
}

void KeysFxApplier::onActiveChanged(bool active)
{
    if (!active)
        return;
    bool missing = false;
    if (!applyFile(&missing))
        static_cast<void>(m_controller.setKeysFx(std::nullopt)); // no good file: no effect, not the one of the last time
}

void KeysFxApplier::onFileMaybeChanged()
{
    if (!m_controller.active())
        return; // read when the lighting is switched on
    bool missing = false;
    if (!applyFile(&missing) && missing)
        static_cast<void>(m_controller.setKeysFx(std::nullopt)); // the file was taken away: so is the effect; a refused file leaves what is shown
}

} // namespace galleond
