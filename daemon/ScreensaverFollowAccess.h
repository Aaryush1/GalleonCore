// SPDX-FileCopyrightText: 2026 Paul Woisard
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

namespace galleond {

// The choice "the keyboard follows the screensaver" (screensaver-follow.json): whether it is on, and how much each key drifts around the colour of the video. It is OFF unless the
// person made the choice, in Bosun, where its state is always shown (AGENTS.md, security and privacy by design, rule 5). One writer: Bosun writes it, galleond only reads it, and no
// program on the bus or the local endpoint can change it. It does not read anything about the keys: it only decides whether the colours of a video are shown on them.
//
//   {"version":1,"allow":true,"variation":15}
//
// "variation" is a whole number of percent, 0 (no drift) to 50. Like every file read from disk it is untrusted: a bounded size, exactly these keys, a true or false, a whole number
// within its bounds, or nothing at all. A file that is missing, oversized or damaged means OFF (and the default variation): nothing is guessed from a part of it.
inline constexpr qint64 MaxScreensaverFollowBytes = 256;
inline constexpr int MaxFollowVariationPercent = 50;
inline constexpr int DefaultFollowVariationPercent = 15;

struct ScreensaverFollowChoice
{
    bool allow = false;
    int variation = DefaultFollowVariationPercent; // percent, 0 to 50

    friend bool operator==(const ScreensaverFollowChoice &, const ScreensaverFollowChoice &) = default;
};

[[nodiscard]] QByteArray encodeScreensaverFollowChoice(const ScreensaverFollowChoice &choice);
// nullopt for anything that is not exactly a good file; `why`, when given, receives a short reason (never the file's content).
[[nodiscard]] std::optional<ScreensaverFollowChoice> parseScreensaverFollowChoice(const QByteArray &bytes, QString *why = nullptr);
// ~/.config/galleoncore/screensaver-follow.json (the config folder of the platform).
[[nodiscard]] QString screensaverFollowPath();
// Atomic (written aside, then renamed). False on failure.
[[nodiscard]] bool writeScreensaverFollowChoice(const QString &path, const ScreensaverFollowChoice &choice);
// What the daemon acts on: the choice of a good file, else off with the default variation.
[[nodiscard]] ScreensaverFollowChoice screensaverFollowChoice(const QString &path);

} // namespace galleond
