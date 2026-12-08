// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <galleon/keyboard/KeysFx.h>

#include <QObject>
#include <QString>
#include <QVariantMap>

#include <optional>
#include <vector>

namespace bosun {

// A READ-ONLY preview of one library effect, for the drawing of a game profile (docs/KEYS_FX.md, "One state for every drawing", piece 3). It is a separate object from
// everything that is real: it only reads a file of the library with the strict reader, keeps the effect in memory and answers what it looks like at a moment. It never writes a
// file (not even active.keys-fx), never plays anything and has no way to reach galleond: nothing here includes the daemon's lighting, the local IPC or D-Bus
// (tools/test_preview_isolation.py checks the includes). Looking at a profile therefore cannot change what the keyboard shows; only the game really running does.
//
// Only the background of the effect is shown. The reactions of an effect (glow, ripple) answer key presses, which a preview never observes, so they are never drawn.
// An empty folder (a preview run of Bosun) shows nothing.
class KeysFxPreviewer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    Q_PROPERTY(QString file READ file NOTIFY changed) // the library file being previewed, "" for none
    Q_PROPERTY(bool usesTextures READ usesTextures NOTIFY changed)

public:
    explicit KeysFxPreviewer(QString folder = {}, QObject *parent = nullptr);

    [[nodiscard]] bool loaded() const { return m_effect.has_value(); }
    [[nodiscard]] QString file() const { return m_file; }
    [[nodiscard]] bool usesTextures() const;

    // The effect of a file of the library, read in full by the strict reader. "" when done, else why not (and nothing is previewed: a refused file never half shows).
    // An empty `file` is the same as clear().
    Q_INVOKABLE [[nodiscard]] QString show(const QString &file);
    Q_INVOKABLE void clear();

    // "#000000" when nothing is previewed.
    Q_INVOKABLE [[nodiscard]] QString colourAt(double seconds) const;
    // {"<led>": "#rrggbb"} for an effect with pictures; empty otherwise.
    Q_INVOKABLE [[nodiscard]] QVariantMap ledColoursAt(double seconds) const;

Q_SIGNALS:
    void changed();

private:
    QString m_folder;
    QString m_file;
    std::optional<galleon::keyboard::KeysFx> m_effect;
    mutable std::optional<std::vector<galleon::keyboard::KeysFxLedColours>> m_looks;
    mutable bool m_looksFor = false;
};

} // namespace bosun
