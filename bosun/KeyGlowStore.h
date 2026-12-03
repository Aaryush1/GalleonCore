// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <KeyGlowAccess.h>

#include <QObject>
#include <QString>

namespace bosun {

// The choice "the keys glow under your fingers", as the settings window holds it: OFF unless the person made it. This effect reads the key presses of the
// keyboard (inside galleond only), so it is the choice of AGENTS.md rule 5 (explicit activation, state shown): read from key-glow.json when the window starts (a
// missing or invalid file means off) and written back at each change, atomically; galleond reads the file and never writes it, and no program can change it.
// An empty path (a preview run) keeps the choice in memory and writes nothing.
//
// `supported` is false where galleond has no source of key presses (a system for which none was written): the window then shows nothing about it, so that it never
// offers a choice that does nothing. Linux has one (the hidraw node of the keyboard) and so has Windows (Raw Input).
class KeyGlowStore : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool allow READ allow NOTIFY changed)
    Q_PROPERTY(bool supported READ supported CONSTANT)
    Q_PROPERTY(QString colour READ colour NOTIFY changed) // "#rrggbb": the colour of the glow, cyan until the person chooses another
    Q_PROPERTY(QString style READ style NOTIFY changed)   // "glow" (the key glows and fades) or "ripple" (a ring spreads from the key)
    Q_PROPERTY(int speed READ speed NOTIFY changed)       // how fast the ring spreads, in millimetres per second (50 to 1000)

public:
    explicit KeyGlowStore(QString path = {}, bool supported = defaultSupported(), QObject *parent = nullptr);

    [[nodiscard]] bool allow() const { return m_choice.allow; }
    [[nodiscard]] bool supported() const { return m_supported; }
    [[nodiscard]] QString colour() const;
    [[nodiscard]] QString style() const;
    [[nodiscard]] int speed() const { return m_choice.speed; }
    // True where galleond has a source of key presses: Linux and Windows, which are the systems that Bosun runs on.
    [[nodiscard]] static constexpr bool defaultSupported() { return true; }

    // "" when done, else why not (the choice in memory is kept even if the file could not be written).
    Q_INVOKABLE [[nodiscard]] QString setAllow(bool allow);
    // The colour of the glow, written as #rrggbb; "" when done, else why not (a text that is not a colour changes nothing). Written with the rest of the choice.
    Q_INVOKABLE [[nodiscard]] QString setColour(const QString &colour);

    // "glow" or "ripple"; "" when done, else why not (any other text changes nothing). Written with the rest of the choice; choosing a style never switches the effect on.
    Q_INVOKABLE [[nodiscard]] QString setStyle(const QString &style);
    // The speed of the ripple in millimetres per second; "" when done, else why not (a speed beyond 50 to 1000 changes nothing).
    Q_INVOKABLE [[nodiscard]] QString setSpeed(int speed);

Q_SIGNALS:
    void changed();

private:
    [[nodiscard]] QString save();

    QString m_path;
    galleond::KeyGlowChoice m_choice;
    bool m_supported = true;
};

} // namespace bosun
