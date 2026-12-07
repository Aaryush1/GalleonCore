// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#include "KeysFxApplier.h"

#include "KeysFxFile.h"
#include "KeysFxLibrary.h"
#include "LightingController.h"

#include <QDebug>
#include <QFile>
#include <QFileInfo>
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

void KeysFxApplier::applyActiveOrNone()
{
    bool missing = false;
    if (!applyFile(&missing))
        static_cast<void>(m_controller.setKeysFx(std::nullopt)); // no good file: no effect, not the one of the last time
}

void KeysFxApplier::setGameEffect(const std::optional<QString> &file)
{
    m_gameEffect.reset();
    if (file) {
        galleon::keyboard::KeysFx effect;
        const QString why = loadKeysFx(QFileInfo(m_path).absolutePath(), *file, &effect);
        if (!why.isEmpty()) {
            qWarning().noquote() << "galleond: lighting: the effect of the game is not used:" << why; // the reason, never the game or the file
        } else if (m_controller.setKeysFx(effect)) {
            m_gameEffect = effect;
            qInfo().noquote() << QStringLiteral("galleond: lighting: the effect of the game: \"%1\" (applied)").arg(QString::fromStdString(effect.name));
            return;
        } else {
            qWarning().noquote() << "galleond: lighting: the effect of the game is refused by the lighting";
        }
    }
    applyActiveOrNone(); // no game effect, or one that cannot be used: the active effect (kept while the lighting is off, read again when it is switched on)
}

void KeysFxApplier::onActiveChanged(bool active)
{
    if (!active)
        return;
    if (m_gameEffect) {
        static_cast<void>(m_controller.setKeysFx(m_gameEffect)); // the game's effect comes back, not the file read at the last switch-on
        return;
    }
    applyActiveOrNone();
}

void KeysFxApplier::onFileMaybeChanged()
{
    if (!m_controller.active())
        return; // read when the lighting is switched on
    if (m_gameEffect)
        return; // the game's effect plays; the active file is read again when the game ends
    bool missing = false;
    if (!applyFile(&missing) && missing)
        static_cast<void>(m_controller.setKeysFx(std::nullopt)); // the file was taken away: so is the effect; a refused file leaves what is shown
}

} // namespace galleond
