// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "ReplacedFileWatcher.h"

#include <QObject>
#include <QString>

namespace galleond {

class LightingController;

// The path of the effect that is played: keys-fx/active.keys-fx in the configuration folder of galleoncore (a person, or later the effect editor of Bosun,
// copies the chosen effect there; deleting the file stops the effect).
[[nodiscard]] QString activeKeysFxPath();

// Applies the active `*.keys-fx` file (KeysFxFile.h, docs/KEYS_FX.md) to the live lighting: read when the lighting is switched on, and again whenever the
// file changes while it is on. Like the appearance file, the file is watched by its folder, and what comes of it is untrusted:
//  - switched on: a good file is the effect; no file, or a file that is refused, is NO effect (the appearance is shown as it is), and the reason is logged
//    (never the content);
//  - while on, a file that becomes refused is IGNORED and the effect shown stays (a half-written or damaged file must not change what the keys show); a file
//    that is deleted takes the effect away;
//  - while off, changes are not read: the file is read when the lighting is switched on.
// A file never switches the lighting on and never switches the detection of key presses on (that is the person's choice in Bosun): it carries colours, times
// and the settings of a reaction, and nothing about key presses. The controller does not know this object.
class KeysFxApplier : public QObject
{
    Q_OBJECT

public:
    KeysFxApplier(LightingController &controller, QString path, QObject *parent = nullptr);

public Q_SLOTS:
    void onActiveChanged(bool active);
    void onFileMaybeChanged();

private:
    // True when a good file was applied; false when there is none or it is refused (`missing` says which).
    bool applyFile(bool *missing);

    LightingController &m_controller;
    QString m_path;
    ReplacedFileWatcher m_watcher;
};

} // namespace galleond
