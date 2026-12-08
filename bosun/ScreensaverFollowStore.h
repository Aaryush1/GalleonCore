// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <ScreensaverFollowAccess.h>

#include <QObject>
#include <QString>

namespace bosun {

// The choice "the keyboard follows the screensaver", as the settings window holds it: OFF unless the person made it (AGENTS.md rule 5: explicit activation, state
// shown). Read from screensaver-follow.json when the window starts (a missing or invalid file means off) and written back at each change, atomically; galleond reads
// the file and never writes it. It concerns colours only: nothing about key presses. An empty path (a preview run) keeps the choice in memory and writes nothing.
class ScreensaverFollowStore : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool allow READ allow NOTIFY changed)
    Q_PROPERTY(int variation READ variation NOTIFY changed) // percent, 0 (the colours of the video only) to 50

public:
    explicit ScreensaverFollowStore(QString path = {}, QObject *parent = nullptr);

    [[nodiscard]] bool allow() const { return m_choice.allow; }
    [[nodiscard]] int variation() const { return m_choice.variation; }

    // "" when done, else why not (the choice in memory is kept even if the file could not be written).
    Q_INVOKABLE [[nodiscard]] QString setAllow(bool allow);
    // "" when done, else why not (a variation beyond 0 to 50 changes nothing). Choosing it never switches the following on.
    Q_INVOKABLE [[nodiscard]] QString setVariation(int percent);

Q_SIGNALS:
    void changed();

private:
    [[nodiscard]] QString save();

    QString m_path;
    galleond::ScreensaverFollowChoice m_choice;
};

} // namespace bosun
